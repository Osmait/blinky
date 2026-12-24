// Plays the sessions of `oracle/folds.mjs`, which says there how the file is: the folds, the lines
// that they hide in the view, where they put the selections, and the guides of indentation.
//
// Usage: folds_replay [FILE]
#include "base/memory.h"
#include "blinky.h"

#include "base/arena.h"
#include "base/result.h"
#include "base/units.h"
#include "json.h"
#include "language/fold_commands.h"
#include "language/fold_given.h"
#include "language/fold_ranges.h"
#include "language/folds.h"
#include "language/folds_world.h"
#include "language/guides.h"
#include "language/heads.h"
#include "language/indents.h"
#include "test.h"
#include "text/blocks.h"
#include "text/document.h"
#include "text/edit.h"
#include "text/positions.h"
#include "text/reader.h"
#include "text/room.h"
#include "view/folding.h"
#include "view/line_walk.h"
#include "view/projection.h"

#include <stdalign.h>
#include <stdbool.h>
#include <stddef.h>
#include <stdint.h>
#include <stdio.h>
#include <string.h>

#define FILE_NAME TEST_PARITY_FOLDER "/recorded/folds.jsonl"
#define RECORD_BYTES_MAX (1U << 20U)
#define NODES_MAX (1U << 17U)
#define TEXT_BYTES_MAX (1U << 15U)
#define LINES_MAX 4096U
#define KEPT_MAX 1000U
#define CURSORS_MAX 64U
#define GIVEN_MAX 64U

static const char *file_name = FILE_NAME;
static alignas(BK_ARENA_ALIGNMENT_BYTES_MAX) uint8_t memory_of_view[1U << 21U];

typedef struct cursor {
    uint32_t anchor;
    uint32_t place;
} cursor;

static struct {
    json record;
    uint32_t seed;
    uint32_t step; // The node of the one that is played.
    uint32_t arguments;
    uint32_t moves_seen; // How many times the folds have set the selections in this step.
    uint32_t indent_size;
    bool has_ranges; // The app gives some.
    folds_world world;
    bk_projection projection;
    bk_folding folding;
    cursor cursors[CURSORS_MAX]; // The first one is the main one.
    uint32_t cursors_count;
    char folds[TEXT_BYTES_MAX]; // What there is after the last step.
    char hidden[TEXT_BYTES_MAX];
    bool lost_lines; // An edit has taken lines away, and the folds are not found again yet.
    bool is_wrong;
} play;

static uint32_t steps_played;
static uint32_t views_apart;

// The record -------------------------------------------------------------------------------------

static uint32_t number_of(uint32_t node) {
    int64_t value = 0;
    TEST_CHECK(node != JSON_NONE);
    TEST_CHECK(json_integer(&play.record, node, &value));
    return (uint32_t)value;
}

static uint32_t number_at(uint32_t list, uint32_t at) {
    return number_of(json_item(&play.record, list, at));
}

static uint32_t argument(uint32_t at) {
    return number_at(play.arguments, at + 1U);
}

static uint32_t items_of(uint32_t node) {
    TEST_CHECK(node != JSON_NONE);
    TEST_CHECK(play.record.nodes[node].kind == JSON_ARRAY);
    return play.record.nodes[node].count;
}

static uint32_t of_step(const char *key) {
    return json_member(&play.record, play.step, key);
}

static void wrong(const char *what) {
    if (play.is_wrong) return;
    play.is_wrong = true;
    const json_node *node = &play.record.nodes[play.step];
    const uint32_t bytes = node->end - node->start;
    (void)fprintf(stderr, "session %u: %s in %.*s\n", play.seed, what,
        (int)(bytes < 600 ? bytes : 600), &play.record.text[node->start]);
}

// Lines and places -------------------------------------------------------------------------------

static bk_reader reader_now(void) {
    return bk_document_reader(play.world.document);
}

static uint32_t line_at(uint32_t byte) {
    const bk_reader reader = reader_now();
    return bk_reader_place(&reader, (bk_byte){byte}).of[BK_SUM_BREAKS];
}

static uint32_t line_start(uint32_t line) {
    const bk_reader reader = reader_now();
    return bk_line_start(&reader, (bk_line){line}).of[BK_SUM_BYTES];
}

static uint32_t cursor_first(const cursor *each) {
    return each->anchor < each->place ? each->anchor : each->place;
}

typedef struct lines_room {
    uint32_t of[CURSORS_MAX];
    bk_fold_lines lines;
} lines_room;

static void line_put(lines_room *room, uint32_t line) {
    uint32_t at = room->lines.count;
    TEST_CHECK(at < CURSORS_MAX);
    for (; at > 0 && room->of[at - 1U] > line; at -= 1) room->of[at] = room->of[at - 1U];
    room->of[at] = line;
    room->lines.count += 1;
    room->lines.of = room->of;
}

// The first line of what is selected, or the one where each selection started.
static void lines_take(lines_room *room, bool from_anchor) {
    *room = (lines_room){.lines = {.count = 0}};
    for (uint32_t at = 0; at < play.cursors_count; at += 1) {
        const cursor *each = &play.cursors[at];
        line_put(room, line_at(from_anchor ? each->anchor : cursor_first(each)));
    }
}

static void cursors_read(uint32_t list) {
    play.cursors_count = items_of(list);
    TEST_CHECK(play.cursors_count > 0);
    TEST_CHECK(play.cursors_count <= CURSORS_MAX);
    for (uint32_t at = 0; at < play.cursors_count; at += 1) {
        const uint32_t pair = json_item(&play.record, list, at);
        play.cursors[at] = (cursor){.anchor = number_at(pair, 0), .place = number_at(pair, 1)};
    }
}

// The folds set the selections. Monaco may join some of them after that.
static void cursors_moved(const cursor *cursors, uint32_t count) {
    const uint32_t moves = of_step("moves");
    if (moves == JSON_NONE || play.moves_seen >= items_of(moves)) {
        wrong("nobody moves the cursors");
        return;
    }
    const uint32_t move = json_item(&play.record, moves, play.moves_seen);
    const uint32_t asked = json_item(&play.record, move, 0);
    play.moves_seen += 1;
    if (items_of(asked) != count) wrong("other cursors move");
    for (uint32_t at = 0; at < count && !play.is_wrong; at += 1) {
        const uint32_t pair = json_item(&play.record, asked, at);
        const bool is_same = number_at(pair, 0) == cursors[at].anchor &&
                             number_at(pair, 1) == cursors[at].place;
        if (!is_same) wrong("a cursor moves to another place");
    }
    cursors_read(json_item(&play.record, move, 1));
}

static void cursor_go(uint32_t line) {
    if (line == BK_FOLD_NONE) return;
    const uint32_t start = line_start(line);
    const cursor moved = {.anchor = start, .place = start};
    cursors_moved(&moved, 1);
}

// The folds --------------------------------------------------------------------------------------

static void view_apply(bool moves_cursors) {
    if (!bk_folding_apply(&play.folding)) return;
    if (!moves_cursors) return;
    cursor moved[CURSORS_MAX];
    bool has_moved = false;
    for (uint32_t at = 0; at < play.cursors_count; at += 1) {
        const cursor *each = &play.cursors[at];
        moved[at].anchor = bk_folding_place(&play.folding, (bk_byte){each->anchor}).at;
        moved[at].place = bk_folding_place(&play.folding, (bk_byte){each->place}).at;
        if (moved[at].anchor != each->anchor || moved[at].place != each->place) has_moved = true;
    }
    if (has_moved) cursors_moved(moved, play.cursors_count);
}

static void ranges_give(void) {
    static bk_fold_given given[GIVEN_MAX];
    const uint32_t ranges = of_step("ranges");
    const uint64_t version = play.world.document->version;
    if (ranges == JSON_NONE && play.has_ranges) wrong("Monaco does not ask for ranges");
    if (ranges == JSON_NONE || play.record.nodes[ranges].kind == JSON_NULL) {
        TEST_CHECK(bk_folds_give(&play.world.folds, version, NULL, 0) == BK_OK);
        return;
    }
    const uint32_t count = items_of(ranges);
    TEST_CHECK(count <= GIVEN_MAX);
    for (uint32_t at = 0; at < count; at += 1) {
        const uint32_t range = json_item(&play.record, ranges, at);
        given[at] = (bk_fold_given){.start_line = number_at(range, 0),
            .end_line = number_at(range, 1),
            .kind = (uint8_t)number_at(range, 2)};
    }
    TEST_CHECK(bk_folds_give(&play.world.folds, version, given, count) == BK_OK);
}

static void settle(void) {
    lines_room room;
    lines_take(&room, false);
    bk_folds_state state = BK_FOLDS_MORE;
    for (uint32_t step = 0; state != BK_FOLDS_DONE; step += 1) {
        TEST_CHECK(step < 1000);
        state = bk_folds_step(&play.world.folds, &room.lines);
        if (state == BK_FOLDS_NEED_RANGES) ranges_give();
    }
    play.lost_lines = false;
    view_apply(true);
}

static void folds_write(char *to) {
    static const char *const sources[] = {"", "u", "r"};
    static const char *const kinds[] = {"", "c", "i", "g", "o"};
    uint32_t size = 0;
    const bk_fold_list *shown = &play.world.folds.shown;
    to[0] = 0;
    for (uint32_t index = 0; index < shown->count; index += 1) {
        const bk_fold_range fold = bk_fold_list_at(shown, index);
        TEST_CHECK(fold.kind <= BK_FOLD_OWN);
        const int written = snprintf(&to[size], TEXT_BYTES_MAX - size, "%s%u-%u%s%s%s",
            index == 0 ? "" : " ", fold.start_line, fold.end_line, sources[fold.source],
            kinds[fold.kind], fold.is_collapsed ? "+" : "");
        TEST_CHECK(written > 0);
        TEST_CHECK((uint32_t)written < TEXT_BYTES_MAX - size);
        size += (uint32_t)written;
    }
}

static void hidden_write(char *to) {
    uint32_t size = 0;
    const bk_reader reader = reader_now();
    const uint32_t lines = bk_line_count(&reader);
    uint32_t first = BK_FOLD_NONE;
    to[0] = 0;
    for (uint32_t line = 0; line <= lines; line += 1) {
        const bool is_hidden = line < lines &&
                               !bk_projection_is_seen(&play.projection, (bk_line){line});
        if (is_hidden && first == BK_FOLD_NONE) first = line;
        if (is_hidden || first == BK_FOLD_NONE) continue;
        const int written = snprintf(
            &to[size], TEXT_BYTES_MAX - size, "%s%u-%u", size == 0 ? "" : " ", first, line - 1U);
        TEST_CHECK(written > 0);
        TEST_CHECK((uint32_t)written < TEXT_BYTES_MAX - size);
        size += (uint32_t)written;
        first = BK_FOLD_NONE;
    }
}

static void lines_check(const char *key, char *last, bool may_differ, void (*write)(char *to)) {
    static char now[TEXT_BYTES_MAX];
    const uint32_t expected = of_step(key);
    if (expected != JSON_NONE) {
        const uint32_t size = json_text(&play.record, expected, last, TEXT_BYTES_MAX - 1U);
        TEST_CHECK(size < TEXT_BYTES_MAX);
        last[size] = 0;
    }
    write(now);
    if (play.is_wrong || strcmp(now, last) == 0) return;
    if (may_differ) {
        views_apart += 1;
        return;
    }
    wrong(key);
    (void)fprintf(stderr, "  there is  %s\n  and not   %s\n", now, last);
}

// The steps --------------------------------------------------------------------------------------

static void step_edit(void) {
    static char texts[TEXT_BYTES_MAX];
    const uint32_t batches = json_item(&play.record, play.arguments, 1);
    for (uint32_t batch_at = 0; batch_at < items_of(batches); batch_at += 1) {
        const uint32_t batch = json_item(&play.record, batches, batch_at);
        blk_edit edits[CURSORS_MAX];
        uint32_t size = 0;
        const uint32_t count = items_of(batch);
        TEST_CHECK(count <= CURSORS_MAX);
        for (uint32_t at = 0; at < count; at += 1) {
            const uint32_t edit = json_item(&play.record, batch, at);
            const uint32_t bytes = json_text(&play.record, json_item(&play.record, edit, 2),
                &texts[size], TEXT_BYTES_MAX - size);
            TEST_CHECK(bytes <= TEXT_BYTES_MAX - size);
            edits[at] = (blk_edit){.start = number_at(edit, 0),
                .end = number_at(edit, 1),
                .text = (const uint8_t *)&texts[size],
                .text_bytes = bytes,
                .flags = number_at(edit, 3) == 1 ? BLK_EDIT_MOVES_ANCHORS : 0};
            size += bytes;
        }
        if (count == 0) continue;
        for (uint32_t at = 0; at < count; at += 1) {
            const uint32_t end = line_at((uint32_t)edits[at].end);
            if (line_at((uint32_t)edits[at].start) != end) play.lost_lines = true;
        }
        const bk_edit_batch command = {.edits = edits, .count = count, .forgets = true};
        bk_answer answer;
        const bk_result result = bk_document_edit(play.world.document, &command, &answer);
        TEST_CHECK(result == BK_OK || result == BK_NOTHING_TO_DO);
    }
}

static void step_options(void) {
    const bk_folds_options options = {.is_enabled = argument(0) == 1,
        .uses_given = argument(1) == 1,
        .folds_imports = argument(2) == 1,
        .opens_after_end = argument(3) == 1,
        .limit = argument(4)};
    bk_folds_options_set(&play.world.folds, &options);
    view_apply(true);
}

static uint32_t saved_read(uint32_t list, bk_fold_saved *saved, uint32_t max) {
    const uint32_t count = items_of(list);
    TEST_CHECK(count <= max);
    for (uint32_t at = 0; at < count; at += 1) {
        const uint32_t each = json_item(&play.record, list, at);
        const uint32_t source = number_at(each, 3);
        TEST_CHECK(source <= BK_FOLD_RECOVERED);
        saved[at] = (bk_fold_saved){.start_line = number_at(each, 0),
            .end_line = number_at(each, 1),
            .is_collapsed = number_at(each, 2) == 1,
            .source = (bk_fold_source)source,
            .checksum = (int32_t)number_at(each, 4)};
    }
    return count;
}

static void step_restore(void) {
    static bk_fold_saved saved[LINES_MAX];
    const uint32_t count = saved_read(json_item(&play.record, play.arguments, 2), saved, LINES_MAX);
    const bk_result result = bk_folds_restore(&play.world.folds, saved, count, argument(0) == 1);
    TEST_CHECK(result == BK_OK || result == BK_NOTHING_TO_DO);
    view_apply(false);
}

static void step_save(void) {
    static bk_fold_saved saved[LINES_MAX];
    static bk_fold_saved expected[LINES_MAX];
    const uint32_t answer = of_step("answer");
    const uint32_t count = saved_read(json_item(&play.record, answer, 1), expected, LINES_MAX);
    if (bk_folds_save(&play.world.folds, saved, LINES_MAX) != count) {
        wrong("other ranges are saved");
        return;
    }
    const bool has_folded_imports = number_at(answer, 0) == 1;
    if (play.world.folds.has_folded_imports != has_folded_imports) wrong("saved imports");
    for (uint32_t at = 0; at < count; at += 1) {
        const bool is_same = saved[at].start_line == expected[at].start_line &&
                             saved[at].end_line == expected[at].end_line &&
                             saved[at].source == expected[at].source &&
                             saved[at].is_collapsed == expected[at].is_collapsed &&
                             saved[at].checksum == expected[at].checksum;
        if (!is_same) wrong("another range is saved");
    }
}

static void step_guides(void) {
    static uint16_t levels[LINES_MAX];
    bk_indents *indents = &play.world.indents;
    const uint32_t count = argument(1);
    TEST_CHECK(count <= LINES_MAX);
    const uint32_t answer = of_step("answer");
    const uint32_t expected = json_item(&play.record, answer, 0);
    if (!bk_guides_of_lines(indents, play.indent_size, argument(0), count, levels)) {
        wrong("some guides are not known");
    }
    for (uint32_t at = 0; at < count; at += 1) {
        if (levels[at] != number_at(expected, at)) wrong("another number of guides");
    }
    const bk_guides_around around = {
        .line = argument(2), .first_line = argument(3), .last_line = argument(4)};
    const bk_guide_active active = bk_guides_active(indents, play.indent_size, &around);
    const uint32_t guide = json_item(&play.record, answer, 1);
    if (!active.is_complete) wrong("the active guide is not known");
    if (active.level != number_at(guide, 2)) wrong("another active guide");
    if (active.start_line != number_at(guide, 0)) wrong("the active guide starts somewhere else");
    if (active.end_line != number_at(guide, 1)) wrong("the active guide ends somewhere else");
}

// `editor.fold` and `editor.unfold`, with arguments.
static void step_fold(bool collapses) {
    lines_room room;
    lines_take(&room, false);
    const uint32_t levels = argument(0);
    const uint32_t direction = json_item(&play.record, play.arguments, 2);
    const uint32_t lines = json_item(&play.record, play.arguments, 3);
    const bool is_up = json_is_text(&play.record, direction, "up");
    const bool is_plain = levels == 0 && json_is_text(&play.record, direction, "");
    if (play.record.nodes[lines].kind == JSON_ARRAY) {
        room.lines.count = 0;
        for (uint32_t at = 0; at < items_of(lines); at += 1) line_put(&room, number_at(lines, at));
    }
    // Without any line, `editor.fold` with levels folds all of them, as Monaco.
    bk_folds *folds = &play.world.folds;
    if (is_plain && collapses) {
        (void)bk_folds_fold(folds, &room.lines);
    } else if (is_up) {
        (void)bk_folds_set_up(folds, collapses, levels == 0 ? 1 : levels, &room.lines);
    } else {
        (void)bk_folds_set_down(folds, collapses, levels == 0 ? 1 : levels, &room.lines);
    }
}

static uint32_t selections_take(bk_fold_selection *selections) {
    for (uint32_t at = 0; at < play.cursors_count; at += 1) {
        const cursor *each = &play.cursors[at];
        const uint32_t start = cursor_first(each);
        const uint32_t end = each->anchor + each->place - start;
        const uint32_t last_line = line_at(end);
        selections[at] = (bk_fold_selection){.first_line = line_at(start),
            .last_line = last_line,
            .ends_at_start = end == line_start(last_line),
            .is_empty = start == end};
    }
    return play.cursors_count;
}

// Monaco sets one selection after another, and the last one stays.
static void step_make(void) {
    bk_fold_selection selections[CURSORS_MAX];
    const uint32_t count = selections_take(selections);
    uint32_t line = 0;
    const bk_result result = bk_folds_make(&play.world.folds, selections, count, &line);
    TEST_CHECK(result == BK_OK || result == BK_NOTHING_TO_DO);
    for (uint32_t at = 0; at < count && play.world.folds.options.is_enabled; at += 1) {
        const bk_fold_selection *each = &selections[at];
        const uint32_t last = each->last_line - (each->ends_at_start ? 1U : 0U);
        if (each->last_line == 0 || last <= each->first_line) continue;
        cursor_go(each->first_line);
        if (line == BK_FOLD_NONE) wrong("no range is made");
    }
    if (line != BK_FOLD_NONE && line != line_at(play.cursors[0].place)) wrong("another line");
}

static void step_press(void) {
    static const bk_fold_click places[] = {
        BK_FOLD_CLICK_ICON, BK_FOLD_CLICK_END, BK_FOLD_CLICK_AFTER};
    TEST_CHECK(argument(1) < 3);
    const bk_fold_press press = {.line = argument(0),
        .where = places[argument(1)],
        .is_around = argument(2) == 1,
        .is_recursive = argument(3) == 1};
    (void)bk_folds_press(&play.world.folds, &press);
}

static bool is_step(const char *name) {
    return json_is_text(&play.record, play.arguments + 1U, name);
}

static void step_go(void) {
    const uint32_t line = line_at(cursor_first(&play.cursors[0]));
    const bk_folds *folds = &play.world.folds;
    if (is_step("gotoParentFold")) cursor_go(bk_folds_parent_line(folds, line));
    if (is_step("gotoPreviousFold")) cursor_go(bk_folds_previous_line(folds, line));
    if (is_step("gotoNextFold")) cursor_go(bk_folds_next_line(folds, line));
}

static void step_reveal(void) {
    lines_room room;
    lines_take(&room, true);
    (void)bk_folds_reveal(&play.world.folds, &room.lines);
}

static bool command_of_lines(void) {
    lines_room room;
    lines_take(&room, false);
    const bk_fold_lines *lines = &room.lines;
    const bk_fold_lines none = {.count = 0};
    bk_folds *folds = &play.world.folds;
    if (is_step("foldRecursively")) {
        return (void)bk_folds_set_down(folds, true, BK_FOLD_LEVELS_ALL, lines), true;
    }
    if (is_step("unfoldRecursively")) {
        return (void)bk_folds_set_down(folds, false, BK_FOLD_LEVELS_ALL, lines), true;
    }
    if (is_step("foldAll") || is_step("unfoldAll")) {
        const bool collapses = is_step("foldAll");
        return (void)bk_folds_set_down(folds, collapses, BK_FOLD_LEVELS_ALL, &none), true;
    }
    if (is_step("toggleFold")) return (void)bk_folds_toggle(folds, 1, lines), true;
    if (is_step("toggleFoldRecursively")) {
        return (void)bk_folds_toggle(folds, BK_FOLD_LEVELS_ALL, lines), true;
    }
    if (is_step("foldAllExcept")) return (void)bk_folds_set_rest(folds, true, lines), true;
    if (is_step("unfoldAllExcept")) return (void)bk_folds_set_rest(folds, false, lines), true;
    if (is_step("foldLevel1")) return (void)bk_folds_fold_level(folds, 1, lines), true;
    if (is_step("foldLevel2")) return (void)bk_folds_fold_level(folds, 2, lines), true;
    if (is_step("foldLevel3")) return (void)bk_folds_fold_level(folds, 3, lines), true;
    if (is_step("foldLevel7")) return (void)bk_folds_fold_level(folds, 7, lines), true;
    return false;
}

static bool command_of_kinds(void) {
    bk_folds *folds = &play.world.folds;
    if (is_step("foldAllBlockComments")) return (void)bk_folds_fold_comments(folds), true;
    if (is_step("foldAllMarkerRegions")) return (void)bk_folds_set_regions(folds, true), true;
    if (is_step("unfoldAllMarkerRegions")) return (void)bk_folds_set_regions(folds, false), true;
    if (is_step("toggleImportFold")) return (void)bk_folds_toggle_imports(folds), true;
    return false;
}

// The ones that wait until everything is found, before and after.
static void step_command(void) {
    settle();
    if (is_step("fold") || is_step("unfold")) {
        step_fold(is_step("fold"));
    } else if (is_step("reveal")) {
        step_reveal();
    } else if (is_step("createFoldingRangeFromSelection")) {
        step_make();
    } else if (is_step("removeManualFoldingRanges")) {
        bk_fold_selection selections[CURSORS_MAX];
        const uint32_t count = selections_take(selections);
        bk_folds_remove_made(&play.world.folds, selections, count);
    } else if (is_step("gotoParentFold") || is_step("gotoPreviousFold") ||
               is_step("gotoNextFold")) {
        step_go();
    } else if (!command_of_lines()) {
        TEST_CHECK(command_of_kinds());
    }
    view_apply(true);
    settle();
}

static void step_play(void) {
    const uint32_t cursors = of_step("cursors");
    if (is_step("edit")) {
        step_edit();
    } else if (is_step("select")) {
        TEST_CHECK(play.moves_seen == 0);
    } else if (is_step("save")) {
        step_save();
    } else if (is_step("restore")) {
        step_restore();
    } else if (is_step("guides")) {
        step_guides();
    } else if (is_step("options")) {
        step_options();
        settle();
    } else if (is_step("forget")) {
        bk_folds_forget_given(&play.world.folds);
        settle();
    } else if (is_step("press")) {
        step_press();
        view_apply(true);
        settle();
    } else if (is_step("settle")) {
        settle();
    } else {
        step_command();
    }
    if (cursors != JSON_NONE) cursors_read(cursors);
    const uint32_t moves = of_step("moves");
    if (moves != JSON_NONE && play.moves_seen != items_of(moves)) wrong("a cursor does not move");
    lines_check("folds", play.folds, false, folds_write);
    // `docs/DIVERGENCES.md`: a line that joins what is left of hidden ones is seen here.
    lines_check("hidden", play.hidden, play.lost_lines, hidden_write);
}

// A session --------------------------------------------------------------------------------------

static void session_open(void) {
    static char text[TEXT_BYTES_MAX];
    const uint32_t size = json_text(
        &play.record, json_member(&play.record, 0, "text"), text, TEXT_BYTES_MAX - 1U);
    TEST_CHECK(size < TEXT_BYTES_MAX);
    text[size] = 0;
    const uint32_t language = number_of(json_member(&play.record, 0, "language"));
    const uint32_t tab_size = number_of(json_member(&play.record, 0, "tab"));
    play.indent_size = number_of(json_member(&play.record, 0, "indent"));
    play.has_ranges = number_of(json_member(&play.record, 0, "app")) == 1;
    const folds_world_options options = {.lines_max = LINES_MAX,
        .limit = BK_FOLDS_LIMIT,
        .kept_max = KEPT_MAX,
        .language = language};
    folds_world_open(&play.world, text, &options);
    const bk_indents_rules rules = heads_rules(language, tab_size);
    bk_indents_rules_set(&play.world.indents, &rules);
    bk_arena arena = bk_arena_open(memory_of_view, sizeof(memory_of_view));
    const bk_projection_limits limits = {
        .spans_max = 8192, .zones_max = 4, .tall_max = 4, .hints_max = 4, .hint_text_max = 256};
    const bk_line_rules line_rules = {
        .widths = {.narrow = 8, .wide = 16, .control = 8, .tab_size = tab_size}, .row_width = 800};
    play.projection = bk_projection_create(&arena, &limits);
    play.folding = bk_folding_create(&arena, BK_FOLDS_LIMIT + KEPT_MAX);
    TEST_CHECK(bk_projection_attach(&play.projection, play.world.document, &line_rules) == BK_OK);
    TEST_CHECK(bk_folding_attach(&play.folding, &play.projection, &play.world.folds) == BK_OK);
    play.cursors[0] = (cursor){0, 0};
    play.cursors_count = 1;
    play.lost_lines = false;
    play.folds[0] = 0;
    play.hidden[0] = 0;
}

static void session_close(void) {
    bk_folding_detach(&play.folding);
    bk_projection_detach(&play.projection);
    folds_world_close(&play.world);
    bk_arena arena = bk_arena_open(memory_of_view, sizeof(memory_of_view));
    bk_memory_allow(arena.memory, arena.size_bytes);
}

static bool session_play(void) {
    play.is_wrong = false;
    play.step = 0;
    play.seed = number_of(json_member(&play.record, 0, "seed"));
    session_open();
    play.arguments = json_member(&play.record, 0, "options");
    // `argument` counts from the second one, which in a step is after its name.
    const uint32_t list = play.arguments;
    const bk_folds_options options = {.is_enabled = number_at(list, 0) == 1,
        .uses_given = number_at(list, 1) == 1,
        .folds_imports = number_at(list, 2) == 1,
        .opens_after_end = number_at(list, 3) == 1,
        .limit = number_at(list, 4)};
    bk_folds_options_set(&play.world.folds, &options);
    const uint32_t steps = json_member(&play.record, 0, "steps");
    uint32_t step = steps + 1U;
    for (uint32_t at = 0; at < items_of(steps) && !play.is_wrong; at += 1) {
        play.step = step;
        play.arguments = json_member(&play.record, step, "do");
        play.moves_seen = 0;
        step_play();
        steps_played += 1;
        step = play.record.nodes[step].next;
    }
    session_close();
    return !play.is_wrong;
}

static void test_the_folds_are_the_ones_of_monaco(void) {
    static char line[RECORD_BYTES_MAX];
    static json_node nodes[NODES_MAX];
    FILE *file = fopen(file_name, "rb");
    TEST_CHECK(file != NULL);
    uint32_t sessions = 0;
    uint32_t different = 0;
    while (fgets(line, sizeof(line), file) != NULL) {
        play.record = (json){.text = line,
            .text_bytes = (uint32_t)strlen(line),
            .nodes = nodes,
            .nodes_max = NODES_MAX};
        TEST_CHECK(line[play.record.text_bytes - 1U] == '\n');
        TEST_CHECK(json_parse(&play.record));
        if (!session_play()) different += 1;
        sessions += 1;
    }
    TEST_CHECK(ferror(file) == 0);
    TEST_CHECK(fclose(file) == 0);
    (void)fprintf(stderr,
        "%u sessions with %u steps, %u views apart until the folds are found, %u different\n",
        sessions, steps_played, views_apart, different);
    TEST_CHECK(sessions > 0);
    TEST_CHECK(different == 0);
}

int main(int count, char **arguments) {
    if (count > 1) file_name = arguments[1];
    static const test_case cases[] = {TEST_CASE(test_the_folds_are_the_ones_of_monaco)};
    return test_run(cases, sizeof(cases) / sizeof(cases[0]));
}

#include "view/folding.h"

#include "base/arena.h"
#include "base/memory.h"
#include "base/result.h"
#include "base/units.h"
#include "language/fold_commands.h"
#include "language/fold_ranges.h"
#include "language/folds.h"
#include "language/folds_world.h"
#include "language/heads.h"
#include "test.h"
#include "text/app.h"
#include "text/blocks.h"
#include "text/document.h"
#include "text/marks.h"
#include "text/positions.h"
#include "text/reader.h"
#include "view/heights.h"
#include "view/line_walk.h"
#include "view/projection.h"
#include "view/spans.h"
#include "view/vertical.h"

#include <stdalign.h>
#include <stdbool.h>
#include <stddef.h>
#include <stdint.h>
#include <string.h>

#define LINES_MAX 4096U
#define RANGES_MAX 60U
#define TALL_MAX 16U

static alignas(BK_ARENA_ALIGNMENT_BYTES_MAX) uint8_t memory_of_view[1U << 16U];
static alignas(BK_ARENA_ALIGNMENT_BYTES_MAX) uint8_t memory_of_projection[1U << 20U];
static folds_world world;
static bk_projection projection;
static bk_folding folding;

static void projection_open(uint32_t spans_max) {
    bk_arena arena = bk_arena_open(memory_of_projection, sizeof(memory_of_projection));
    const bk_projection_limits limits = {.spans_max = spans_max,
        .zones_max = 4,
        .tall_max = TALL_MAX,
        .hints_max = 4,
        .hint_text_max = 256};
    const bk_line_rules rules = {
        .widths = {.narrow = 8, .wide = 16, .control = 8, .tab_size = 4}, .row_width = 800};
    projection = bk_projection_create(&arena, &limits);
    TEST_CHECK(bk_projection_attach(&projection, world.document, &rules) == BK_OK);
    bk_vertical_row_height_set(&projection, 20);
}

static void projection_close(void) {
    bk_projection_detach(&projection);
    bk_arena arena = bk_arena_open(memory_of_projection, sizeof(memory_of_projection));
    bk_memory_allow(arena.memory, arena.size_bytes);
}

static void view_open(const char *text, uint32_t language, uint32_t spans_max) {
    const folds_world_options options = {
        .lines_max = LINES_MAX, .limit = 40, .kept_max = RANGES_MAX - 40U, .language = language};
    folds_world_open(&world, text, &options);
    bk_arena arena = bk_arena_open(memory_of_view, sizeof(memory_of_view));
    folding = bk_folding_create(&arena, RANGES_MAX);
    projection_open(spans_max);
    TEST_CHECK(bk_folding_attach(&folding, &projection, &world.folds) == BK_OK);
}

static uint32_t view_lines(void) {
    const bk_reader reader = bk_document_reader(world.document);
    return bk_line_count(&reader);
}

static void view_close(void) {
    bk_folding_detach(&folding);
    for (uint32_t line = 0; line < view_lines(); line += 1) {
        TEST_CHECK(bk_projection_is_seen(&projection, (bk_line){line}));
    }
    projection_close();
    folds_world_close(&world);
    bk_arena arena = bk_arena_open(memory_of_view, sizeof(memory_of_view));
    bk_memory_allow(arena.memory, arena.size_bytes);
}

static bool fold_at(uint32_t line) {
    const bk_fold_lines lines = {.of = &line, .count = 1};
    return bk_folds_fold(&world.folds, &lines);
}

// The numbers of the lines that are hidden, one after another.
static void view_check(const char *expected) {
    char line[256] = "";
    uint32_t size = 0;
    const uint32_t lines = view_lines();
    for (uint32_t at = 0; at < lines; at += 1) {
        if (bk_projection_is_seen(&projection, (bk_line){at})) continue;
        TEST_CHECK(size + 4U < sizeof(line));
        TEST_CHECK(at < 10);
        line[size] = (char)('0' + at);
        size += 1;
        line[size] = 0;
    }
    TEST_CHECK(strcmp(line, expected) == 0);
}

static void test_the_view_hides_what_is_folded(void) {
    view_open("a\n b\n  c\n d\ne\n f\ng", HEADS_PLAIN, 64);
    folds_world_settle(&world);
    TEST_CHECK(!bk_folding_apply(&folding));
    TEST_CHECK(fold_at(2));
    TEST_CHECK(bk_folding_apply(&folding));
    view_check("2");
    TEST_CHECK(!bk_folding_apply(&folding));
    TEST_CHECK(fold_at(0));
    TEST_CHECK(fold_at(4));
    TEST_CHECK(bk_folding_apply(&folding));
    view_check("1235");
    // A place that is hidden goes to the end of what is seen above, and another one stays.
    TEST_CHECK(bk_folding_place(&folding, (bk_byte){4}).at == 1);
    TEST_CHECK(bk_folding_place(&folding, (bk_byte){1}).at == 1);
    TEST_CHECK(bk_folding_place(&folding, (bk_byte){0}).at == 0);
    // Only some lines are seen again.
    const uint32_t line = 2;
    const bk_fold_lines lines = {.of = &line, .count = 1};
    TEST_CHECK(bk_folds_reveal(&world.folds, &lines));
    TEST_CHECK(bk_folding_apply(&folding));
    view_check("5");
    view_close();
}

static void test_the_edits_move_what_is_hidden(void) {
    view_open("a\n b\n c\nd\n e\nf", HEADS_PLAIN, 64);
    folds_world_settle(&world);
    TEST_CHECK(fold_at(0));
    TEST_CHECK(fold_at(3));
    TEST_CHECK(bk_folding_apply(&folding));
    view_check("124");
    app_edit(world.document, 0, 0, "\n");
    view_check("235");
    // The same lines, but in another place, and the selections have to be looked at.
    folds_world_settle(&world);
    TEST_CHECK(bk_folding_apply(&folding));
    TEST_CHECK(!bk_folding_apply(&folding));
    view_check("235");
    // A letter does not hide other lines.
    app_edit(world.document, 0, 0, "x");
    folds_world_settle(&world);
    TEST_CHECK(!bk_folding_apply(&folding));
    view_close();
}

static void test_a_text_always_has_a_line_that_is_seen(void) {
    view_open("a\n b\n c", HEADS_PLAIN, 64);
    folds_world_settle(&world);
    TEST_CHECK(fold_at(0));
    TEST_CHECK(bk_folding_apply(&folding));
    view_check("12");
    // The range does not go down with its first line, and another part of the program hides it.
    TEST_CHECK(bk_projection_show(&projection, (bk_line){1}, 2, BK_HIDDEN_BY_FOLDS) == BK_OK);
    TEST_CHECK(bk_projection_hide(&projection, (bk_line){0}, 1, BK_HIDDEN_BY_APP) == BK_OK);
    folding.version += 1;
    folding.count = 0;
    TEST_CHECK(bk_folding_apply(&folding));
    TEST_CHECK(folding.left_out == 1);
    view_check("0");
    // With the first line it can be hidden, once the folds change.
    TEST_CHECK(bk_projection_show(&projection, (bk_line){0}, 1, BK_HIDDEN_BY_APP) == BK_OK);
    bk_folds_touch(&world.folds);
    TEST_CHECK(bk_folding_apply(&folding));
    TEST_CHECK(folding.left_out == 0);
    view_check("12");
    view_close();
}

static void test_the_last_line_that_is_seen_goes_away(void) {
    view_open("a\n b\n c\nd", HEADS_PLAIN, 64);
    folds_world_settle(&world);
    TEST_CHECK(fold_at(0));
    TEST_CHECK(bk_folding_apply(&folding));
    TEST_CHECK(bk_projection_hide(&projection, (bk_line){0}, 1, BK_HIDDEN_BY_APP) == BK_OK);
    view_check("012");
    // The projection shows all of them, and the next change hides the ones of the fold again.
    app_edit(world.document, 7, 9, "");
    view_check("");
    bk_folds_touch(&world.folds);
    TEST_CHECK(bk_folding_apply(&folding));
    view_check("12");
    view_close();
}

static void text_add(char *text, uint32_t at, const char *added) {
    uint32_t bytes = 0;
    for (; added[bytes] != 0; bytes += 1) text[at + bytes] = added[bytes];
    TEST_CHECK(bytes > 0);
}

// The ranges without room are not tried again if nothing changed (#109).
static void test_what_has_no_room_waits_for_it(void) {
    static char text[512];
    for (uint32_t at = 0; at < 40; at += 1) text_add(text, at * 5U, "a\n b\n");
    view_open(text, HEADS_PLAIN, 40);
    folds_world_settle(&world);
    for (uint32_t line = 0; line < 80; line += 2) TEST_CHECK(fold_at(line));
    TEST_CHECK(bk_folding_apply(&folding));
    const uint32_t left_out = folding.left_out;
    TEST_CHECK(left_out > 0 && left_out < 40);
    const uint64_t hides = projection.hides;
    for (uint32_t turn = 0; turn < 5; turn += 1) {
        app_edit(world.document, 0, 0, "x");
        folds_world_settle(&world);
        bk_folds_touch(&world.folds);
        TEST_CHECK(!bk_folding_apply(&folding));
        TEST_CHECK(projection.hides == hides);
        TEST_CHECK(folding.left_out == left_out);
    }
    // With other ranges there is room again.
    const bk_fold_lines all = {.of = NULL, .count = 0};
    (void)bk_folds_set_down(&world.folds, false, BK_FOLD_LEVELS_ALL, &all);
    TEST_CHECK(fold_at(78));
    TEST_CHECK(bk_folding_apply(&folding));
    TEST_CHECK(folding.left_out == 0);
    TEST_CHECK(!bk_projection_is_seen(&projection, (bk_line){79}));
    TEST_CHECK(bk_projection_is_seen(&projection, (bk_line){1}));
    view_close();
}

// Somebody else takes the room, and gives it back without any change of the folds.
static void test_what_had_no_room_is_hidden_when_there_is(void) {
    static char text[512];
    memset(text, 0, sizeof(text));
    for (uint32_t at = 0; at < 40; at += 1) text_add(text, at * 5U, "a\n b\n");
    view_open(text, HEADS_PLAIN, 40);
    folds_world_settle(&world);
    uint32_t line = 0;
    while (bk_projection_hide(&projection, (bk_line){line}, 1, BK_HIDDEN_BY_APP) == BK_OK) {
        line += 2;
    }
    TEST_CHECK(line > 0 && line < 70);
    TEST_CHECK(fold_at(78));
    TEST_CHECK(bk_folding_apply(&folding));
    TEST_CHECK(folding.left_out == 1);
    TEST_CHECK(bk_projection_is_seen(&projection, (bk_line){79}));
    const uint64_t hides = projection.hides;
    TEST_CHECK(!bk_folding_apply(&folding)); // There is no more room than before.
    TEST_CHECK(projection.hides == hides);
    TEST_CHECK(bk_projection_show(&projection, (bk_line){0}, line, BK_HIDDEN_BY_APP) == BK_OK);
    TEST_CHECK(bk_folding_apply(&folding));
    TEST_CHECK(folding.left_out == 0);
    TEST_CHECK(!bk_projection_is_seen(&projection, (bk_line){79}));
    TEST_CHECK(!bk_folding_apply(&folding));
    view_close();
}

static void test_the_ranges_may_cross_after_an_edit(void) {
    view_open("a\n b\nc\n d\ne", HEADS_PLAIN, 64);
    folds_world_settle(&world);
    TEST_CHECK(fold_at(0));
    TEST_CHECK(fold_at(2));
    TEST_CHECK(bk_folding_apply(&folding));
    view_check("13");
    // The second one starts where the first one ends, and both grow with what is written there.
    app_edit(world.document, 4, 6, "");
    app_edit(world.document, 4, 4, "\n\n");
    folds_world_check(&world, "0-3+ 1-4+");
    bk_folds_touch(&world.folds);
    TEST_CHECK(bk_folding_apply(&folding));
    view_check("1234");
    TEST_CHECK(folding.count == 1);
    // The line where the second one starts is hidden too, so nothing goes there.
    const bk_reader reader = bk_document_reader(world.document);
    const bk_byte last = {bk_reader_line(&reader, (bk_line){4}).start};
    TEST_CHECK(bk_folding_place(&folding, last).at == 1);
    // What hides a line opens also if it is not around the one that starts there.
    const uint32_t line = 1;
    const bk_fold_lines lines = {.of = &line, .count = 1};
    TEST_CHECK(bk_folds_reveal(&world.folds, &lines));
    folds_world_check(&world, "0-3 1-4+");
    TEST_CHECK(bk_folding_apply(&folding));
    view_check("234");
    view_close();
}

// The lines of a fold that could not be hidden are seen, and that says nothing of the other folds:
// what they hid is still of them after an edit (#789).
static void test_what_was_left_out_is_seen_and_the_rest_is_not(void) {
    view_open("a\n  b\n  c\nd\n  e\n  f", HEADS_PLAIN, 64);
    folds_world_settle(&world);
    TEST_CHECK(bk_projection_hide(&projection, (bk_line){0}, 1, BK_HIDDEN_BY_APP) == BK_OK);
    TEST_CHECK(bk_projection_hide(&projection, (bk_line){3}, 3, BK_HIDDEN_BY_APP) == BK_OK);
    TEST_CHECK(fold_at(0));
    TEST_CHECK(fold_at(3));
    TEST_CHECK(bk_folding_apply(&folding));
    TEST_CHECK(folding.left_out == 1);
    view_check("0345");
    // One more line in the first fold, and the last line is in none.
    app_edit(world.document, 3, 3, "\n");
    app_edit(world.document, 17, 19, "");
    folds_world_settle(&world);
    folds_world_check(&world, "0-3+ 2-3 4-5+");
    TEST_CHECK(bk_folding_apply(&folding));
    TEST_CHECK(bk_projection_show(&projection, (bk_line){0}, 7, BK_HIDDEN_BY_APP) == BK_OK);
    TEST_CHECK(bk_projection_is_seen(&projection, (bk_line){6}));
    const bk_fold_lines all = {.of = NULL, .count = 0};
    TEST_CHECK(bk_folds_set_down(&world.folds, false, BK_FOLD_LEVELS_ALL, &all));
    TEST_CHECK(bk_folding_apply(&folding));
    view_check("");
    view_close();
}

static bool tall_add(uint32_t line, bk_mark *tall) {
    const bk_reader reader = bk_document_reader(world.document);
    const bk_line_bytes at = bk_reader_line(&reader, (bk_line){line});
    const bk_mark_range range = {.start = at.start, .end = at.end};
    return bk_vertical_tall_add(&projection, range, BK_ROW_PARTS * 2U, tall) == BK_OK;
}

// Two folds that an edit leaves together, under lines that the app hides, are one span. To show
// only one of them needs room, and there is none: all that the folds hide is shown anyway.
static void test_what_is_shown_again_needs_no_room(void) {
    for (uint32_t closes = 0; closes < 2; closes += 1) {
        static char text[512];
        memset(text, 0, sizeof(text));
        text_add(text, 0, "a\n  b\n  c\nd\n  e\n  f\n");
        for (uint32_t at = 0; at < 40; at += 1) text_add(text, 20U + (at * 2U), "g\n");
        view_open(text, HEADS_PLAIN, 32);
        folds_world_settle(&world);
        TEST_CHECK(fold_at(0));
        TEST_CHECK(fold_at(3));
        TEST_CHECK(bk_folding_apply(&folding));
        TEST_CHECK(bk_projection_hide(&projection, (bk_line){1}, 5, BK_HIDDEN_BY_APP) == BK_OK);
        app_edit(world.document, 9, 11, "");
        uint32_t line = 6;
        while (bk_projection_hide(&projection, (bk_line){line}, 1, BK_HIDDEN_BY_APP) == BK_OK) {
            line += 2;
        }
        TEST_CHECK(line > 6 && line < 40);
        for (; bk_projection_has_room(&projection); line += 2) {
            bk_mark tall;
            TEST_CHECK(tall_add(line, &tall));
        }
        const bk_fold_lines all = {.of = NULL, .count = 0};
        (void)bk_folds_set_down(&world.folds, false, BK_FOLD_LEVELS_ALL, &all);
        folds_world_settle(&world);
        if (closes == 0) (void)bk_folding_apply(&folding);
        if (closes == 1) bk_folding_detach(&folding);
        for (uint32_t at = 0; at < view_lines(); at += 1) {
            const uint32_t by = bk_spans_at_line(&projection.spans, at).hidden_by;
            TEST_CHECK((by & BK_HIDDEN_BY_FOLDS) == 0);
        }
        if (closes == 1)
            TEST_CHECK(bk_folding_attach(&folding, &projection, &world.folds) == BK_OK);
        TEST_CHECK(
            bk_projection_show(&projection, (bk_line){0}, view_lines(), BK_HIDDEN_BY_APP) == BK_OK);
        view_close();
    }
}

typedef struct view_model {
    bk_fold_hidden fired[RANGES_MAX]; // What Monaco had the last time that it said something.
    uint32_t count;
    bool has_line_changes;
} view_model;

// `updateHiddenRanges` says something if the ranges are not the same, or if lines moved.
static void model_apply(view_model *model) {
    static bool hidden[LINES_MAX];
    bk_fold_hidden next[RANGES_MAX];
    uint32_t count = 0;
    const uint32_t lines = view_lines();
    memset(hidden, 0, sizeof(hidden));
    const uint64_t version = folding.version;
    const bool is_first = !folding.is_applied;
    const bk_fold_list *shown = &world.folds.shown;
    for (uint32_t index = 0; index < shown->count; index += 1) {
        const bk_fold_range fold = bk_fold_list_at(shown, index);
        if (!fold.is_collapsed) continue;
        for (uint32_t line = fold.start_line + 1U; line <= fold.end_line; line += 1) {
            hidden[line] = true;
        }
    }
    uint32_t at = 0;
    while (count < RANGES_MAX && bk_folds_hidden_next(&world.folds, &at, &next[count])) count += 1;
    bool says = model->has_line_changes || count != model->count;
    for (uint32_t index = 0; index < count && !says; index += 1) {
        says = next[index].first != model->fired[index].first ||
               next[index].last != model->fired[index].last;
    }
    // Until the folds change, what an edit adds is seen or not as the line that it is in.
    const bool is_new = is_first || world.folds.version != version;
    says = says && is_new;
    TEST_CHECK(bk_folding_apply(&folding) == says);
    TEST_CHECK(folding.left_out == 0);
    for (uint32_t line = 0; line < lines && is_new; line += 1) {
        TEST_CHECK(bk_projection_is_seen(&projection, (bk_line){line}) == !hidden[line]);
    }
    if (!says) return;
    model->has_line_changes = false;
    model->count = count;
    memcpy(model->fired, next, sizeof(next));
}

static uint32_t pick(test_random *random, uint32_t limit) {
    TEST_CHECK(limit > 0);
    return (test_random_next(random) >> 8U) % limit;
}

static void model_edit(view_model *model, test_random *random) {
    static const char *const texts[] = {"", "", "x", "\n", "\n  a", "\n\n", "a\n  b\n    c\n"};
    const bk_reader reader = bk_document_reader(world.document);
    const uint32_t size = bk_reader_end(&reader).of[BK_SUM_BYTES];
    const uint32_t start = pick(random, size + 1U);
    const uint32_t kind = pick(random, 12);
    uint32_t bytes = kind < 4 ? pick(random, 16) : 0;
    if (kind == 4) bytes = pick(random, size + 1U);
    const uint32_t end = start + bytes < size ? start + bytes : size;
    const char *text = texts[pick(random, 7)];
    const uint32_t first = bk_reader_place(&reader, (bk_byte){start}).of[BK_SUM_BREAKS];
    const uint32_t last = bk_reader_place(&reader, (bk_byte){end}).of[BK_SUM_BREAKS];
    if (model->count > 0 && (first != last || strchr(text, '\n') != NULL)) {
        model->has_line_changes = true;
    }
    app_edit(world.document, start, end, text);
}

static void model_command(test_random *random) {
    const uint32_t line = pick(random, view_lines());
    const bk_fold_lines lines = {.of = &line, .count = 1};
    switch (pick(random, 5)) {
    case 0:
        (void)bk_folds_toggle(&world.folds, 1, &lines);
        break;
    case 1:
        (void)bk_folds_set_down(&world.folds, false, BK_FOLD_LEVELS_ALL, &lines);
        break;
    case 2:
        (void)bk_folds_reveal(&world.folds, &lines);
        break;
    default:
        (void)bk_folds_fold(&world.folds, &lines);
        break;
    }
}

static void test_any_edits_and_folds_hide_what_monaco_hides(void) {
    test_random random = {.state = 77};
    for (uint32_t round = 0; round < 200; round += 1) {
        view_open("a\n  b\n    c\n  d\n\ne\n  f\n  g\nh\n", pick(&random, 3), 512);
        view_model model = {.count = 0};
        for (uint32_t step = 0; step < 200; step += 1) {
            const uint32_t action = pick(&random, 8);
            if (action < 3) model_edit(&model, &random);
            if (action == 3 || action == 4) model_command(&random);
            if (action > 4) folds_world_settle(&world);
            // Several things may happen before the view knows of them.
            if (pick(&random, 3) > 0) model_apply(&model);
            const bk_reader reader = bk_document_reader(world.document);
            if (bk_line_count(&reader) > 200) {
                model.has_line_changes = model.count > 0;
                app_edit(world.document, 0, bk_reader_end(&reader).of[BK_SUM_BYTES], "a\n b\n c");
            }
        }
        view_close();
    }
}

typedef struct room_tall {
    bk_mark of[TALL_MAX];
    uint32_t count;
} room_tall;

// With little room, and with an app that hides lines too. What the folds hide is always of a fold,
// and with nothing left out it is all that they have.
static void room_check(void) {
    static bool hidden[LINES_MAX];
    const uint32_t lines = view_lines();
    const bk_fold_list *shown = &world.folds.shown;
    memset(hidden, 0, sizeof(hidden));
    for (uint32_t index = 0; index < shown->count; index += 1) {
        const bk_fold_range fold = bk_fold_list_at(shown, index);
        for (uint32_t line = fold.start_line + 1U; line <= fold.end_line; line += 1) {
            hidden[line] = hidden[line] || fold.is_collapsed;
        }
    }
    for (uint32_t line = 0; line < lines; line += 1) {
        const uint32_t by = bk_spans_at_line(&projection.spans, line).hidden_by;
        const bool is_of_folds = (by & BK_HIDDEN_BY_FOLDS) != 0;
        TEST_CHECK(!is_of_folds || hidden[line]);
        TEST_CHECK(is_of_folds || !hidden[line] || folding.left_out > 0);
    }
}

// What is seen between two folds goes away, so what they hide is together.
static void room_join(test_random *random) {
    if (folding.count < 2) return;
    const uint32_t index = 1U + pick(random, folding.count - 1U);
    const uint32_t last = folding.hidden[index - 1U].last;
    const uint32_t first = folding.hidden[index].first;
    if (first <= last + 1U) return;
    const bk_reader reader = bk_document_reader(world.document);
    const uint32_t start = bk_reader_line(&reader, (bk_line){last}).end;
    app_edit(world.document, start, bk_reader_line(&reader, (bk_line){first - 1U}).end, "");
}

// Some rows are taller, until there is no room for one more.
static void room_take(test_random *random, room_tall *tall, uint32_t most) {
    TEST_CHECK(tall->count <= TALL_MAX);
    for (uint32_t left = most; left > 0 && tall->count < TALL_MAX; left -= 1) {
        if (!bk_projection_has_room(&projection)) break;
        if (tall_add(pick(random, view_lines()), &tall->of[tall->count])) tall->count += 1;
    }
}

// `BK_INVALID` if no line would be seen.
static void room_hide(uint32_t line, uint32_t count) {
    const bk_result result = bk_projection_hide(
        &projection, (bk_line){line}, count, BK_HIDDEN_BY_APP);
    TEST_CHECK(result == BK_OK || result == BK_LIMIT_REACHED || result == BK_INVALID);
}

// An app hides some lines, shows others, and has some rows that are taller, which take room too.
static void room_app(test_random *random, room_tall *tall) {
    const uint32_t lines = view_lines();
    const uint32_t line = pick(random, lines);
    const uint32_t count = 1U + pick(random, lines - line < 6U ? lines - line : 6U);
    const uint32_t kind = pick(random, 6);
    if (kind < 3) room_hide(line, count);
    if (kind == 3) {
        const bk_result result = bk_projection_show(
            &projection, (bk_line){line}, count, BK_HIDDEN_BY_APP);
        TEST_CHECK(result == BK_OK || result == BK_LIMIT_REACHED);
    }
    if (kind == 4) room_take(random, tall, pick(random, 2) == 0 ? 1U : TALL_MAX);
    for (uint32_t left = kind == 5 ? 1U + pick(random, TALL_MAX) : 0; left > 0; left -= 1) {
        if (tall->count == 0) break;
        tall->count -= 1;
        bk_vertical_tall_remove(&projection, tall->of[tall->count]);
    }
}

// The folds go away before the app shows its lines, and there is no room. Everything is folded, and
// some lines went away since then, so what two folds hide may be together under the ones of the
// app.
static void room_folds_leave(test_random *random, room_tall *tall, uint32_t spans_max) {
    const bk_fold_lines all = {.of = NULL, .count = 0};
    folds_world_settle(&world);
    (void)bk_folds_set_down(&world.folds, true, BK_FOLD_LEVELS_ALL, &all);
    (void)bk_folding_apply(&folding);
    const uint32_t line = pick(random, view_lines());
    const uint32_t count = 1U + pick(random, view_lines() - line);
    room_hide(line, count);
    for (uint32_t left = pick(random, 4); left > 0; left -= 1) room_join(random);
    room_take(random, tall, TALL_MAX);
    bk_folding_detach(&folding);
    for (uint32_t at = 0; at < view_lines(); at += 1) {
        const uint32_t by = bk_spans_at_line(&projection.spans, at).hidden_by;
        TEST_CHECK((by & BK_HIDDEN_BY_FOLDS) == 0);
    }
    // They go to another view, at times with everything open: it hid nothing yet.
    projection_close();
    projection_open(spans_max);
    tall->count = 0;
    TEST_CHECK(bk_folding_attach(&folding, &projection, &world.folds) == BK_OK);
    if (pick(random, 2) == 0) {
        (void)bk_folds_set_down(&world.folds, false, BK_FOLD_LEVELS_ALL, &all);
    }
    (void)bk_folding_apply(&folding);
    room_check();
    TEST_CHECK(!bk_folding_apply(&folding));
}

static void test_any_room_hides_only_what_is_folded(void) {
    test_random random = {.state = 789};
    uint32_t left_out = 0;
    for (uint32_t round = 0; round < 600; round += 1) {
        // Eight ranges are kept for the zones, and each one takes two spans.
        const uint32_t spans_max = 19U + pick(&random, 20);
        view_open("a\n  b\n    c\n  d\n\ne\n  f\n  g\nh\n", pick(&random, 3), spans_max);
        view_model model = {.count = 0};
        room_tall tall = {.count = 0};
        for (uint32_t step = 0; step < 120 && view_lines() < 200U; step += 1) {
            const uint32_t action = pick(&random, 11);
            if (action < 3) model_edit(&model, &random);
            if (action == 3 || action == 4) model_command(&random);
            if (action == 5 || action == 6) room_app(&random, &tall);
            if (action == 7) room_join(&random);
            if (action > 7) folds_world_settle(&world);
            if (pick(&random, 3) == 0) continue;
            const bool is_new = !folding.is_applied || folding.version != world.folds.version;
            (void)bk_folding_apply(&folding);
            left_out += folding.left_out;
            if (is_new) room_check();
        }
        if (pick(&random, 2) == 0) room_folds_leave(&random, &tall, spans_max);
        TEST_CHECK(
            bk_projection_show(&projection, (bk_line){0}, view_lines(), BK_HIDDEN_BY_APP) == BK_OK);
        view_close(); // And without the folds, everything is seen.
    }
    TEST_CHECK(left_out > 100U);
}

int main(void) {
    static const test_case cases[] = {
        TEST_CASE(test_the_view_hides_what_is_folded),
        TEST_CASE(test_the_edits_move_what_is_hidden),
        TEST_CASE(test_a_text_always_has_a_line_that_is_seen),
        TEST_CASE(test_the_last_line_that_is_seen_goes_away),
        TEST_CASE(test_what_has_no_room_waits_for_it),
        TEST_CASE(test_what_had_no_room_is_hidden_when_there_is),
        TEST_CASE(test_the_ranges_may_cross_after_an_edit),
        TEST_CASE(test_what_was_left_out_is_seen_and_the_rest_is_not),
        TEST_CASE(test_what_is_shown_again_needs_no_room),
        TEST_CASE(test_any_edits_and_folds_hide_what_monaco_hides),
        TEST_CASE(test_any_room_hides_only_what_is_folded),
    };
    return test_run(cases, sizeof(cases) / sizeof(cases[0]));
}

// Every command with every limit, from the smallest value up to the one that is enough: it is
// refused and nothing changes, or it does the same as with room for all. `limits_test.c` chooses
// them at random, and here none is left out.
#define BLK_UNSTABLE
#include "blinky.h"
#include "blinky_grammars.h"

#include "growth/sweep_commands.h"
#include "test.h"
#include "text/app.h"

#include <stdbool.h>
#include <stdint.h>
#include <stdio.h>
#include <string.h>

#define TEXT_BYTES 512U
#define CURSORS 16U
#define ENOUGH_TIMES 3U // So many values that are enough, one after another, and it ends.
#define VALUES_MAX 1200U
#define ROOM_TURNS 8U

typedef enum room_limit {
    ROOM_TEXT, // Of the document, which can have more later. The others are of the editor.
    ROOM_UNDO_STEPS,
    ROOM_EDITS,
    ROOM_EDITS_TEXT,
    ROOM_LINE,
    ROOM_SORT_LINES,
    ROOM_FIND,
    ROOM_CLOSED,
    ROOM_COMPOSE,
    ROOM_GROUPS,
    ROOM_SELECTIONS,
    ROOM_CURSOR_UNDO,
    ROOM_LIMITS,
} room_limit;

static const char *const limit_names[ROOM_LIMITS] = {"text_bytes_max", "undo_steps_max",
    "edits_max", "text_bytes_max of the editor", "line_bytes_max", "sort_lines_max",
    "find_bytes_max", "closed_max", "compose_bytes_max", "undo_groups_max", "undo_selections_max",
    "cursor_undo_selections_max"};

static const char *const texts[] = {
    "if (one) {\n    two(\"three\");\n\n    /* four */ five;  \n}\n    five;\n",
    "word word word word",
    "",
};

/// What is seen of an editor. `text_bytes` is first, so that nothing before the text is not known.
typedef struct room_seen {
    uint8_t text[TEXT_BYTES];
    uint64_t text_bytes;
    uint64_t version;
    blk_selection selections[CURSORS];
    uint32_t selections_count;
} room_seen;

/// Making them takes longer than all the rest, so every world has the same ones.
static app_memory languages_memory;
static blk_languages *languages;

typedef struct room_world {
    app_memory memory;
    bool has_forgotten; // Some of undo went away to make room, and the answer said it.
    blk_document *document;
    blk_editor *editor;
} room_world;

static uint32_t limit_or(room_limit limit, room_limit which, uint32_t value, uint32_t enough) {
    return limit == which ? value : enough;
}

/// False if so little is refused already when the objects are made.
static bool world_open(room_world *self, const char *text, room_limit limit, uint32_t value) {
    *self = (room_world){.document = NULL};
    const blk_allocator allocator = app_allocator(&self->memory);
    const uint64_t bytes = strlen(text);
    const uint32_t room = limit_or(limit, ROOM_TEXT, value, 65536);
    const blk_document_options document = {.size = sizeof(document),
        .allocator = allocator,
        .text = (const uint8_t *)text,
        .text_bytes = bytes,
        .text_bytes_max = bytes + room,
        .undo_steps_max = limit_or(limit, ROOM_UNDO_STEPS, value, 256),
        .edits_max = 16,
        .anchors_max = 1024};
    if (blk_document_create(&document, &self->document) != BLK_OK) return false;
    const blk_editor_options editor = {.size = sizeof(editor),
        .cursors_max = CURSORS,
        .allocator = allocator,
        .document = self->document,
        .edits_max = limit_or(limit, ROOM_EDITS, value, 256),
        .text_bytes_max = limit_or(limit, ROOM_EDITS_TEXT, value, 4096),
        .undo_groups_max = limit_or(limit, ROOM_GROUPS, value, 16),
        .undo_selections_max = limit_or(limit, ROOM_SELECTIONS, value, 128),
        .line_bytes_max = limit_or(limit, ROOM_LINE, value, 1024),
        .closed_max = limit_or(limit, ROOM_CLOSED, value, 32),
        .compose_bytes_max = limit_or(limit, ROOM_COMPOSE, value, 1024),
        .sort_lines_max = limit_or(limit, ROOM_SORT_LINES, value, 64),
        .cursor_undo_selections_max = limit_or(limit, ROOM_CURSOR_UNDO, value, 128),
        .find_bytes_max = limit_or(limit, ROOM_FIND, value, 256),
        .snippet_markers_max = 16,
        .snippet_bytes_max = 256,
        .snippet_edits_max = 4,
        .linked_ranges_max = 4};
    if (blk_editor_create(&editor, &self->editor) != BLK_OK) {
        TEST_CHECK(blk_document_destroy(self->document) == BLK_OK);
        TEST_CHECK(self->memory.alive == 0);
        return false;
    }
    TEST_CHECK(blk_editor_language_set(self->editor, languages, 0) == BLK_OK);
    return true;
}

static void world_close(room_world *self) {
    blk_editor_destroy(self->editor);
    TEST_CHECK(blk_document_destroy(self->document) == BLK_OK);
    TEST_CHECK(self->memory.alive == 0);
}

static void world_see(const room_world *self, room_seen *seen) {
    *seen = (room_seen){.text_bytes = 0};
    const blk_text *text = blk_document_text(self->document);
    TEST_CHECK(blk_text_end(text).byte <= TEXT_BYTES);
    TEST_CHECK(blk_text_read(text, 0, seen->text, TEXT_BYTES, &seen->text_bytes) == BLK_OK);
    blk_document_info info = {.size = sizeof(info)};
    TEST_CHECK(blk_document_info_get(self->document, &info) == BLK_OK);
    seen->version = info.version;
    seen->selections_count = blk_editor_selections(self->editor, seen->selections, CURSORS);
    TEST_CHECK(seen->selections_count <= CURSORS);
}

static bool is_same_text(const room_seen *left, const room_seen *right) {
    return left->text_bytes == right->text_bytes &&
           memcmp(left->text, right->text, TEXT_BYTES) == 0;
}

static bool is_same(const room_seen *left, const room_seen *right) {
    if (!is_same_text(left, right) || left->selections_count != right->selections_count)
        return false;
    for (uint32_t index = 0; index < left->selections_count; index += 1) {
        const blk_selection *one = &left->selections[index];
        const blk_selection *other = &right->selections[index];
        if (one->anchor != other->anchor || one->cursor != other->cursor) return false;
    }
    return true;
}

/// Where the cursors are: one, one in each line or each word, or everything is selected.
static void world_select(room_world *self, uint32_t shape) {
    const blk_text *text = blk_document_text(self->document);
    const uint64_t end = blk_text_end(text).byte;
    blk_selection places[CURSORS] = {{.anchor = 0, .cursor = shape == 2 ? end : end / 2U}};
    if (shape == 0) places[0].anchor = places[0].cursor;
    uint32_t count = 1;
    if (shape == 1) {
        room_seen now;
        world_see(self, &now);
        for (uint64_t at = 0; at < end && count < 8U; at += 1) {
            if (now.text[at] != '\n' && now.text[at] != ' ') continue;
            places[count] = (blk_selection){.anchor = at, .cursor = at};
            count += 1;
        }
    }
    TEST_CHECK(blk_editor_select(self->editor, places, count, NULL) == BLK_OK);
}

static blk_result world_do(
    room_world *self, const sweep_command *command, blk_editor_answer *answer, uint64_t skipped) {
    const char *text = command->text == NULL ? "" : command->text;
    TEST_CHECK(skipped <= strlen(text));
    *answer = (blk_editor_answer){.size = sizeof(*answer)};
    const blk_editor_command asked = {.size = sizeof(asked),
        .kind = command->kind,
        .flags = command->flags | BLK_HOW_WITHOUT_TOKENS,
        .way = command->way,
        .text = (const uint8_t *)&text[skipped],
        .text_bytes = strlen(text) - skipped};
    return blk_editor_do(self->editor, &asked, answer);
}

static const char *said = "";
static bool is_right = true;

#define ROOM_CHECK(condition)                                                                      \
    do {                                                                                           \
        if (!(condition)) {                                                                        \
            (void)fprintf(stderr, "%s: %s\n", said, #condition);                                   \
            is_right = false;                                                                      \
        }                                                                                          \
    } while (false)

/// What was refused changed nothing, but for the letters that it says that were typed.
static void refused_check(
    const room_world *self, const room_seen *before, const blk_editor_answer *answer) {
    ROOM_CHECK(answer->limit_full != 0);
    if (answer->missing_bytes > 0) {
        ROOM_CHECK(
            answer->limit_full == BLK_FULL_TEXT || answer->limit_full == BLK_FULL_UNDO_STEPS);
    }
    if (answer->text_done > 0) return;
    room_seen after;
    world_see(self, &after);
    ROOM_CHECK(is_same(before, &after));
    ROOM_CHECK(answer->is_edited == 0);
}

/// Runs it until it is done, with as much more room as it asks for. False if a limit refused it.
static bool world_try(room_world *self, const sweep_command *command, blk_result *done) {
    uint64_t skipped = 0;
    for (uint32_t turn = 0; turn < ROOM_TURNS; turn += 1) {
        room_seen before;
        blk_editor_answer answer;
        world_see(self, &before);
        *done = world_do(self, command, &answer, skipped);
        self->has_forgotten = self->has_forgotten || answer.undo_forgotten > 0;
        if (*done != BLK_LIMIT_REACHED) return true;
        refused_check(self, &before, &answer);
        skipped += answer.text_done;
        if (answer.missing_bytes == 0) return false;
        TEST_CHECK(blk_document_reserve(self->document, answer.missing_bytes) == BLK_OK);
    }
    const bool has_ended = false; // It asks for room and does not take it.
    ROOM_CHECK(has_ended);
    return false;
}

/// Undo leaves what there was, if nothing of it was forgotten.
static void world_undo(room_world *self, const room_seen *first) {
    blk_answer answer = {.size = sizeof(answer)};
    blk_result done = BLK_OK;
    for (uint32_t turn = 0; turn < 32U && done == BLK_OK; turn += 1) {
        done = blk_document_undo(self->document, &answer);
        if (done != BLK_LIMIT_REACHED || answer.missing_bytes == 0) continue;
        TEST_CHECK(blk_document_reserve(self->document, answer.missing_bytes) == BLK_OK);
        done = blk_document_undo(self->document, &answer);
    }
    ROOM_CHECK(done == BLK_NOTHING_TO_DO);
    room_seen now;
    world_see(self, &now);
    ROOM_CHECK(self->has_forgotten || is_same_text(&now, first));
}

/// What some commands need to have something to do. False if there is no room for that.
static bool world_prepare(room_world *self, uint32_t kind) {
    blk_editor_answer answer;
    blk_result done = BLK_OK;
    const sweep_command typed = {.kind = BLK_DO_TYPE, .text = "a"};
    const sweep_command right = {.kind = BLK_DO_RIGHT};
    const sweep_command undo = {.kind = BLK_DO_UNDO};
    const sweep_command back = {.kind = BLK_DO_CURSOR_UNDO};
    const sweep_command start = {.kind = BLK_DO_COMPOSE_START, .flags = BLK_HOW_KEYBOARD};
    if (kind == BLK_DO_UNDO || kind == BLK_DO_REDO) done = world_do(self, &typed, &answer, 0);
    if (done == BLK_LIMIT_REACHED) return false;
    if (kind == BLK_DO_REDO) done = world_do(self, &undo, &answer, 0);
    if (kind == BLK_DO_CURSOR_UNDO || kind == BLK_DO_CURSOR_REDO) {
        done = world_do(self, &right, &answer, 0);
    }
    if (kind == BLK_DO_CURSOR_REDO) done = world_do(self, &back, &answer, 0);
    if (kind == BLK_DO_COMPOSE || kind == BLK_DO_COMPOSE_END) {
        done = world_do(self, &start, &answer, 0);
    }
    return done != BLK_LIMIT_REACHED; // Nothing to do is the same with any room.
}

/// Whether this limit is not one that refuses. A longer line is not read by the rules, so its pairs
/// are not closed, and a cursor that does not fit in what `cursorUndo` keeps is not kept.
static bool is_another_way(room_limit limit, uint32_t kind) {
    if (limit == ROOM_LINE) return kind == BLK_DO_TYPE;
    return limit == ROOM_CURSOR_UNDO && (kind == BLK_DO_CURSOR_UNDO || kind == BLK_DO_CURSOR_REDO);
}

typedef struct room_case {
    const sweep_command *command;
    const char *text;
    uint32_t shape;
    const room_seen *all; // What it leaves with room for all, and what it answers.
    blk_result all_done;
} room_case;

/// One value of a limit. True if it is enough for the command.
static bool value_check(const room_case *what, room_limit limit, uint32_t value, bool was_enough) {
    room_world self;
    if (!world_open(&self, what->text, limit, value)) return false;
    room_seen first;
    room_seen now;
    world_see(&self, &first);
    world_select(&self, what->shape);
    blk_result done = BLK_OK;
    bool is_enough = false;
    bool is_known = false;
    if (world_prepare(&self, what->command->kind) && world_try(&self, what->command, &done)) {
        world_see(&self, &now);
        is_enough = done == what->all_done && is_same(&now, what->all);
        is_known = is_another_way(limit, what->command->kind);
        ROOM_CHECK(is_enough || is_known);
    }
    ROOM_CHECK(is_enough || !was_enough); // More room is never worse.
    if (limit != ROOM_UNDO_STEPS) world_undo(&self, &first);
    world_close(&self);
    return is_enough;
}

/// Every value of a limit, up to some that are enough.
static void limit_check(const room_case *what, room_limit limit) {
    uint32_t enough = 0;
    for (uint32_t value = 1; value < VALUES_MAX && enough < ENOUGH_TIMES; value += 1) {
        enough += value_check(what, limit, value, enough > 0) ? 1U : 0U;
        if (is_right) continue;
        (void)fprintf(stderr, "  with %s = %u\n", limit_names[limit], value);
        return;
    }
    ROOM_CHECK(enough == ENOUGH_TIMES);
}

static void every_command(uint32_t text, uint32_t shape) {
    const blk_allocator allocator = app_allocator(&languages_memory);
    const blk_grammar *grammar = blk_grammar_typescript();
    TEST_CHECK(blk_languages_create(&allocator, &grammar, 1, &languages) == BLK_OK);
    uint32_t wrong = 0;
    for (uint32_t at = 0; at < sweep_commands_count; at += 1) {
        const sweep_command *command = &sweep_commands[at];
        if (command->keys != NULL) continue;
        room_world self;
        room_seen all;
        blk_result done = BLK_OK;
        said = command->name;
        TEST_CHECK(world_open(&self, texts[text], ROOM_LIMITS, 0));
        world_select(&self, shape);
        TEST_CHECK(world_prepare(&self, command->kind));
        TEST_CHECK(world_try(&self, command, &done));
        world_see(&self, &all);
        world_close(&self);
        for (uint32_t limit = 0; limit < ROOM_LIMITS; limit += 1) {
            is_right = true;
            const room_case what = {command, texts[text], shape, &all, done};
            limit_check(&what, (room_limit)limit);
            wrong += is_right ? 0U : 1U;
        }
    }
    blk_languages_destroy(languages);
    TEST_CHECK(languages_memory.alive == 0);
    TEST_CHECK(wrong == 0);
}

#define EVERY_COMMAND(name_, text_, shape_)                                                        \
    static void name_(void) {                                                                      \
        every_command((text_), (shape_));                                                          \
    }
EVERY_COMMAND(one_cursor_in_code, 0, 0)
EVERY_COMMAND(many_cursors_in_code, 0, 1)
EVERY_COMMAND(all_of_the_code_selected, 0, 2)
EVERY_COMMAND(one_cursor_in_a_line, 1, 0)
EVERY_COMMAND(many_cursors_in_a_line, 1, 1)
EVERY_COMMAND(a_line_selected, 1, 2)
EVERY_COMMAND(nothing_written, 2, 0)

int main(void) {
    static const test_case cases[] = {
        TEST_CASE(one_cursor_in_code),
        TEST_CASE(many_cursors_in_code),
        TEST_CASE(all_of_the_code_selected),
        TEST_CASE(one_cursor_in_a_line),
        TEST_CASE(many_cursors_in_a_line),
        TEST_CASE(a_line_selected),
        TEST_CASE(nothing_written),
    };
    return test_run(cases, sizeof(cases) / sizeof(cases[0]));
}

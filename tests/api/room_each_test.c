// Every command with every limit, from the smallest value up to the one that is enough: it is
// refused and nothing changes, or it does the same as with room for all. `limits_test.c` chooses
// them at random, and here none is left out.
#define BLK_UNSTABLE
#include "blinky.h"

#include "api/command_world.h"
#include "growth/sweep_commands.h"
#include "test.h"

#include <stdbool.h>
#include <stdint.h>
#include <stdio.h>
#include <string.h>

#define ENOUGH_TIMES 3U // So many values that are enough, one after another, and it ends.
#define VALUES_MAX 1200U
#define ROOM_TURNS 8U

static const char *const limit_names[ROOM_LIMITS] = {"text_bytes_max", "undo_steps_max",
    "anchors_max", "edits_max", "text_bytes_max of the editor", "line_bytes_max", "sort_lines_max",
    "find_bytes_max", "closed_max", "compose_bytes_max", "undo_groups_max", "undo_selections_max",
    "cursor_undo_selections_max", "edits of the author"};

static const char *const texts[] = {
    "if (one) {\n    two(\"three\");\n\n    /* four */ five;  \n}\n    five;\n",
    "word word word word",
    "",
    "(a b) [c d] {e f} (g h)",      // A pair for each cursor.
    "// one\n    // two\nthree;\n", // Lines that are comments already.
    // What the others do not have: tabs, a wrong indentation, a number, and a strange line break.
    "if a\nfooBar(41)\n\t\tx\xE2\x80\xA8y\nend\n",
};

#define TEXTS (uint32_t)(sizeof(texts) / sizeof(texts[0]))
#define SHAPES 4U

/// Only the last text is in Ruby, whose lines have rules of indentation.
static uint32_t language_of(const char *text) {
    return text == texts[TEXTS - 1U] ? COMMAND_RUBY : COMMAND_TYPESCRIPT;
}

static blk_piece piece_of(const char *text) {
    return (blk_piece){.text = (const uint8_t *)text, .text_bytes = strlen(text)};
}

/// Where the cursors are: one, one in each line or each word, everything is selected, or some
/// letters before the middle, which can go somewhere else.
static void world_select(command_world *self, uint32_t shape) {
    const blk_text *text = blk_document_text(self->document);
    const uint64_t end = blk_text_end(text).byte;
    blk_selection places[COMMAND_CURSORS] = {{.anchor = 0, .cursor = shape == 2 ? end : end / 2U}};
    if (shape == 0) places[0].anchor = places[0].cursor;
    if (shape == 3 && end > 0) places[0] = (blk_selection){.anchor = end / 4U, .cursor = end / 2U};
    uint32_t count = 1;
    if (shape == 1) {
        command_seen now;
        command_world_see(self, &now);
        for (uint64_t at = 0; at < end && count < 8U; at += 1) {
            if (now.text[at] != '\n' && now.text[at] != ' ') continue;
            places[count] = (blk_selection){.anchor = at, .cursor = at};
            count += 1;
        }
    }
    TEST_CHECK(blk_editor_select(self->editor, places, count, NULL) == BLK_OK);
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

/// Which one an app has to make larger. BLK_FULL_NONE for the ones that never refuse a command.
static uint32_t limit_full_of(room_limit limit) {
    static const uint32_t names[ROOM_LIMITS] = {[ROOM_TEXT] = BLK_FULL_TEXT,
        [ROOM_UNDO_STEPS] = BLK_FULL_UNDO_STEPS,
        [ROOM_ANCHORS] = BLK_FULL_ANCHORS,
        [ROOM_EDITS] = BLK_FULL_EDITS,
        [ROOM_EDITS_TEXT] = BLK_FULL_EDITS_TEXT,
        [ROOM_LINE] = BLK_FULL_LINE,
        [ROOM_SORT_LINES] = BLK_FULL_SORT_LINES,
        [ROOM_FIND] = BLK_FULL_FIND,
        [ROOM_AUTHOR] = BLK_FULL_AUTHOR};
    TEST_CHECK(limit < ROOM_LIMITS);
    return names[limit];
}

/// What was refused changed nothing, but for the letters that it says that were typed.
static void refused_check(
    const command_world *self, const command_seen *before, const blk_editor_answer *answer) {
    ROOM_CHECK(answer->limit_full == limit_full_of(self->limit));
    if (answer->missing_bytes > 0) {
        ROOM_CHECK(
            answer->limit_full == BLK_FULL_TEXT || answer->limit_full == BLK_FULL_UNDO_STEPS);
    }
    if (answer->text_done > 0) return;
    command_seen after;
    command_world_see(self, &after);
    ROOM_CHECK(command_seen_is_same(before, &after));
    ROOM_CHECK(answer->is_edited == 0);
}

/// Runs it until it is done, with as much more room as it asks for. False if a limit refused it.
static bool world_try(command_world *self, const sweep_command *command, blk_result *done) {
    uint64_t skipped = 0;
    for (uint32_t turn = 0; turn < ROOM_TURNS; turn += 1) {
        command_seen before;
        blk_editor_answer answer;
        command_world_see(self, &before);
        *done = command_world_do(self, command, &answer, skipped);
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
static void world_undo(command_world *self, const command_seen *first) {
    blk_answer answer = {.size = sizeof(answer)};
    blk_result done = BLK_OK;
    for (uint32_t turn = 0; turn < 32U && done == BLK_OK; turn += 1) {
        done = blk_document_undo(self->document, &answer);
        if (done != BLK_LIMIT_REACHED || answer.missing_bytes == 0) continue;
        TEST_CHECK(blk_document_reserve(self->document, answer.missing_bytes) == BLK_OK);
        done = blk_document_undo(self->document, &answer);
    }
    ROOM_CHECK(done == BLK_NOTHING_TO_DO);
    command_seen now;
    command_world_see(self, &now);
    ROOM_CHECK(self->has_forgotten || command_seen_is_text(&now, first));
}

/// Whether this limit is not one that refuses. A longer line is not read by the rules, so its pairs
/// are not closed, its indentation is the one that it had, and a selection does not grow to a word
/// of it. A cursor that does not fit in what `cursorUndo` keeps is not kept, and undo of a group
/// whose selections do not fit leaves the cursor where the text changed.
static bool is_another_way(room_limit limit, uint32_t kind) {
    static const uint32_t by_rules[] = {BLK_DO_TYPE, BLK_DO_GROW, BLK_DO_SHRINK, BLK_DO_REINDENT,
        BLK_DO_REINDENT_SELECTED, BLK_DO_LINE_BEFORE, BLK_DO_LINE_AFTER, BLK_DO_LINE_BREAK,
        BLK_DO_MOVE_LINES};
    if (limit == ROOM_LINE) {
        for (uint32_t at = 0; at < sizeof(by_rules) / sizeof(by_rules[0]); at += 1) {
            if (kind == by_rules[at]) return true;
        }
        return false;
    }
    if (kind == BLK_DO_UNDO || kind == BLK_DO_REDO) return limit == ROOM_SELECTIONS;
    return limit == ROOM_CURSOR_UNDO && (kind == BLK_DO_CURSOR_UNDO || kind == BLK_DO_CURSOR_REDO);
}

/// The same for the places of the document. A cursor without its two, which `anchors_max` asks for,
/// stays in its column when what is before it changes, and a pair without its three is not closed.
static bool is_without_places(uint32_t value, uint32_t kind, uint32_t cursors) {
    TEST_CHECK(cursors > 0);
    TEST_CHECK(cursors <= COMMAND_CURSORS);
    return value < 2U * cursors || (kind == BLK_DO_TYPE && value < (2U + 3U) * cursors);
}

typedef struct room_case {
    const sweep_command *command;
    const char *text;
    uint32_t shape;
    const command_seen *all; // What it leaves with room for all, and what it answers.
    blk_result all_done;
} room_case;

/// One value of a limit. True if it is enough for the command.
static bool value_check(const room_case *what, room_limit limit, uint32_t value, bool was_enough) {
    command_world self;
    if (!command_world_open(&self, piece_of(what->text), language_of(what->text), limit, value))
        return false;
    command_seen first;
    command_seen now;
    world_select(&self, what->shape);
    command_world_see(&self, &first);
    blk_result done = BLK_OK;
    bool is_enough = false;
    bool is_known = false;
    if (command_world_prepare(&self, what->command->kind) &&
        world_try(&self, what->command, &done)) {
        command_world_see(&self, &now);
        is_enough = done == what->all_done && command_seen_is_same(&now, what->all);
        is_known = limit == ROOM_ANCHORS
                       ? is_without_places(value, what->command->kind, first.selections_count)
                       : is_another_way(limit, what->command->kind);
        ROOM_CHECK(is_enough || is_known);
    }
    ROOM_CHECK(is_enough || !was_enough); // More room is never worse.
    if (limit != ROOM_UNDO_STEPS && limit != ROOM_AUTHOR) world_undo(&self, &first);
    command_world_close(&self);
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
    command_languages_open();
    uint32_t wrong = 0;
    const test_part part = test_part_asked();
    for (uint32_t at = part.at; at < sweep_commands_count; at += part.count) {
        const sweep_command *command = &sweep_commands[at];
        if (command->keys != NULL) continue;
        command_world self;
        command_seen all;
        blk_result done = BLK_OK;
        said = command->name;
        TEST_CHECK(command_world_open(
            &self, piece_of(texts[text]), language_of(texts[text]), ROOM_LIMITS, 0));
        world_select(&self, shape);
        TEST_CHECK(command_world_prepare(&self, command->kind));
        TEST_CHECK(world_try(&self, command, &done));
        command_world_see(&self, &all);
        command_world_close(&self);
        for (uint32_t limit = 0; limit < ROOM_LIMITS; limit += 1) {
            const bool is_undo = command->kind == BLK_DO_UNDO || command->kind == BLK_DO_REDO;
            if (limit == ROOM_AUTHOR && is_undo) continue;
            is_right = true;
            const room_case what = {command, texts[text], shape, &all, done};
            limit_check(&what, (room_limit)limit);
            wrong += is_right ? 0U : 1U;
        }
    }
    command_languages_close();
    TEST_CHECK(wrong == 0);
}

/// What is done is not in the text nor in the cursors, or another test has to look for it: only a
/// command that waits for colours leaves a sequence open.
static bool is_unseen(uint32_t kind) {
    return kind == BLK_DO_COMPOSE_START || kind == BLK_DO_COMPOSE_END || kind == BLK_DO_MARK_SET ||
           kind == BLK_DO_MARK_CANCEL || kind == BLK_DO_SNIPPET_LEAVE ||
           kind == BLK_DO_SEQUENCE_CONTINUE || kind == BLK_DO_SEQUENCE_CANCEL;
}

/// A command that never has anything to do passes all of the others, and checks nothing.
static void every_command_does_something(void) {
    command_languages_open();
    uint32_t idle = 0;
    const test_part part = test_part_asked();
    for (uint32_t at = part.at; at < sweep_commands_count; at += part.count) {
        const sweep_command *command = &sweep_commands[at];
        if (command->keys != NULL || is_unseen(command->kind)) continue;
        bool does = false;
        for (uint32_t way = 0; way < TEXTS * SHAPES && !does; way += 1) {
            command_world self;
            command_seen first;
            command_seen after;
            blk_result done = BLK_OK;
            said = command->name;
            TEST_CHECK(command_world_open(&self, piece_of(texts[way / SHAPES]),
                language_of(texts[way / SHAPES]), ROOM_LIMITS, 0));
            world_select(&self, way % SHAPES);
            TEST_CHECK(command_world_prepare(&self, command->kind));
            command_world_see(&self, &first);
            TEST_CHECK(world_try(&self, command, &done));
            command_world_see(&self, &after);
            does = done == BLK_OK && !command_seen_is_same(&first, &after);
            command_world_close(&self);
        }
        if (!does) (void)fprintf(stderr, "%s: it changed nothing in any text\n", command->name);
        idle += does ? 0U : 1U;
    }
    command_languages_close();
    TEST_CHECK(idle == 0);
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
EVERY_COMMAND(some_letters_selected, 0, 3)
EVERY_COMMAND(all_of_the_comments_selected, 4, 2)
EVERY_COMMAND(one_cursor_in_strange_code, 5, 0)
EVERY_COMMAND(all_of_the_strange_code_selected, 5, 2)
EVERY_COMMAND(some_strange_letters_selected, 5, 3)
EVERY_COMMAND(many_cursors_in_pairs, 3, 1)

int main(void) {
    static const test_case cases[] = {
        TEST_CASE(one_cursor_in_code),
        TEST_CASE(many_cursors_in_code),
        TEST_CASE(all_of_the_code_selected),
        TEST_CASE(one_cursor_in_a_line),
        TEST_CASE(many_cursors_in_a_line),
        TEST_CASE(a_line_selected),
        TEST_CASE(nothing_written),
        TEST_CASE(some_letters_selected),
        TEST_CASE(all_of_the_comments_selected),
        TEST_CASE(one_cursor_in_strange_code),
        TEST_CASE(all_of_the_strange_code_selected),
        TEST_CASE(some_strange_letters_selected),
        TEST_CASE(many_cursors_in_pairs),
        TEST_CASE(every_command_does_something),
    };
    return test_run(cases, sizeof(cases) / sizeof(cases[0]));
}

#include "view/cursor_rows.h"

#include "base/arena.h"
#include "base/result.h"
#include "base/units.h"
#include "edit/cursor.h"
#include "edit/cursors.h"
#include "edit/editor.h"
#include "edit/moves.h"
#include "edit/rows.h"
#include "json.h"
#include "test.h"
#include "text/app.h"
#include "text/blocks.h"
#include "text/document.h"
#include "text/marks.h"
#include "text/positions.h"
#include "text/reader.h"
#include "view/cursor_rows_model.h"
#include "view/hints.h"
#include "view/line_rows.h"
#include "view/line_walk.h"
#include "view/projection.h"
#include "view/row_order.h"
#include "view/row_text.h"
#include "view/scroll.h"
#include "view/spans.h"
#include "view/vertical.h"
#include "view/widths.h"
#include "view/wrapping.h"

#include <stdalign.h>
#include <stdbool.h>
#include <stddef.h>
#include <stdint.h>
#include <stdio.h>
#include <stdlib.h>
#include <string.h>

#define NARROW 10U
#define TEXT_MAX 8192U
#define LINE_MAX (1U << 17U)
#define NODES_MAX (1U << 15U)
#define CURSORS_MAX 256U
#define STATE_NUMBERS 15U
#define ACTIONS 1500U

typedef struct view {
    app_memory memory;
    bk_document *document;
    bk_projection projection;
    bk_cursor_rows rows;
    bk_editor editor;
    json record;
    uint32_t others; // Cursors that Monaco moved to the other side when only the rows changed.
} view;

static char line[LINE_MAX];
static json_node nodes[NODES_MAX];
static bk_line_rules rules;
static alignas(BK_ARENA_ALIGNMENT_BYTES_MAX) uint8_t memory_of_view[8U << 20U];
static bk_rows_screen screen;

// Reading ----------------------------------------------------------------------------------------

static bool line_read(view *self, FILE *file) {
    if (fgets(line, sizeof(line), file) == NULL) return false;
    const size_t bytes = strlen(line);
    TEST_CHECK(bytes > 0 && line[bytes - 1U] == '\n');
    self->record = (json){
        .text = line, .text_bytes = (uint32_t)bytes, .nodes = nodes, .nodes_max = NODES_MAX};
    TEST_CHECK(json_parse(&self->record));
    return true;
}

static uint32_t member(const view *self, const char *key) {
    const uint32_t node = json_member(&self->record, 0, key);
    TEST_CHECK(node != JSON_NONE);
    return node;
}

static int32_t number(const view *self, uint32_t node) {
    int64_t value = 0;
    TEST_CHECK(json_integer(&self->record, node, &value));
    TEST_CHECK(value >= INT32_MIN && value <= INT32_MAX);
    return (int32_t)value;
}

static uint32_t number_at(const view *self, uint32_t list, uint32_t at) {
    const int32_t value = number(self, json_item(&self->record, list, at));
    TEST_CHECK(value >= 0);
    return (uint32_t)value;
}

static bool flag(const view *self, uint32_t node) {
    TEST_CHECK(node != JSON_NONE);
    return self->record.nodes[node].kind == JSON_TRUE;
}

static bool flag_at(const view *self, uint32_t list, uint32_t at) {
    return flag(self, json_item(&self->record, list, at));
}

static uint32_t text_read(const view *self, uint32_t node, char *to, uint32_t to_bytes) {
    const uint32_t bytes = json_text(&self->record, node, to, to_bytes);
    TEST_CHECK(bytes < to_bytes);
    to[bytes] = '\0';
    return bytes;
}

// The view ---------------------------------------------------------------------------------------

static bk_rows_screen screen_recorded(void *context) {
    TEST_CHECK(context != NULL);
    return screen;
}

static void hints_read(view *self) {
    static char text[TEXT_MAX];
    const uint32_t list = member(self, "hints");
    for (uint32_t index = 0; json_item(&self->record, list, index) != JSON_NONE; index += 1) {
        const uint32_t item = json_item(&self->record, list, index);
        const bk_reader reader = bk_document_reader(self->document);
        const bk_line at_line = {number_at(self, item, 0)};
        const uint32_t at = bk_line_start(&reader, at_line).of[BK_SUM_BYTES] +
                            number_at(self, item, 1);
        const uint32_t stops = number_at(self, item, 4);
        TEST_CHECK(stops <= BK_HINT_STOPS_NONE);
        const bk_hint_options options = {
            .mark = {.range = {.start = at, .end = at}, .flags = BK_MARK_END_AFTER},
            .is_after = number_at(self, item, 2) != 0,
            .stops = (bk_hint_stops)stops,
            .text = (const uint8_t *)text,
            .text_bytes = text_read(self, json_item(&self->record, item, 3), text, sizeof(text)),
        };
        bk_mark added;
        TEST_CHECK(bk_projection_hint_add(&self->projection, &options, &added) == BK_OK);
    }
}

static bk_editor editor_create(view *self, bk_arena *arena, uint32_t page_size, bool is_sticky) {
    const bk_editor_options options = {.document = self->document,
        .cursors_max = CURSORS_MAX,
        .edits_max = CURSORS_MAX,
        .text_bytes_max = 4096,
        .undo_groups_max = 64,
        .undo_selections_max = 256,
        .line_bytes_max = 4096,
        .pattern_ways_max = 1024,
        .pattern_marks_words = 256,
        .closed_max = 4,
        .compose_bytes_max = 256,
        .settings = {.tab_size = 4,
            .indent_size = 4,
            .cursors_limit = CURSORS_MAX,
            .page_size = page_size,
            .is_sticky_tab_stops = is_sticky,
            .is_inserting_spaces = true,
            .is_using_tab_stops = true,
            .is_trimming = true,
            .is_merging_overlaps = true}};
    return bk_editor_create(arena, &options);
}

static void view_open(view *self) {
    static char text[TEXT_MAX];
    (void)text_read(self, member(self, "text"), text, sizeof(text));
    self->memory = (app_memory){.allocations = 0};
    self->document = app_document(&self->memory, text, 1U << 20U);
    bk_arena arena = bk_arena_open(memory_of_view, sizeof(memory_of_view));
    const bk_projection_limits limits = {
        .spans_max = 256, .zones_max = 4, .tall_max = 4, .hints_max = 8, .hint_text_max = 512};
    self->projection = bk_projection_create(&arena, &limits);
    rules.row_width = (uint64_t)number(self, member(self, "column")) * NARROW;
    const int32_t indent = number(self, member(self, "indent"));
    TEST_CHECK(indent >= 0 && indent <= BK_WRAPPING_INDENT_DEEP);
    rules.indent = (bk_wrapping_indent)indent;
    TEST_CHECK(bk_projection_attach(&self->projection, self->document, &rules) == BK_OK);
    hints_read(self);
    const uint32_t page_size = (uint32_t)number(self, member(self, "page"));
    self->editor = editor_create(self, &arena, page_size, flag(self, member(self, "sticky")));
    bk_cursor_rows_open(&self->rows, &self->projection, NULL);
    self->rows.rows.screen = screen_recorded;
    bk_editor_rows_set(&self->editor, &self->rows.rows);
}

static void view_close(view *self) {
    bk_editor_leave(&self->editor);
    bk_projection_detach(&self->projection);
    TEST_CHECK(bk_document_destroy(self->document) == BK_OK);
}

// Commands ---------------------------------------------------------------------------------------

typedef struct named_command {
    const char *name;
    bk_do_kind kind;
    bool is_selecting;
    bool is_page;
} named_command;

static const named_command commands[] = {
    {"CursorLeft", BK_DO_LEFT, false, false},
    {"CursorLeftSelect", BK_DO_LEFT, true, false},
    {"CursorRight", BK_DO_RIGHT, false, false},
    {"CursorRightSelect", BK_DO_RIGHT, true, false},
    {"CursorUp", BK_DO_UP, false, false},
    {"CursorUpSelect", BK_DO_UP, true, false},
    {"CursorDown", BK_DO_DOWN, false, false},
    {"CursorDownSelect", BK_DO_DOWN, true, false},
    {"CursorPageUp", BK_DO_UP, false, true},
    {"CursorPageDown", BK_DO_DOWN, false, true},
    {"CursorPageDownSelect", BK_DO_DOWN, true, true},
    {"CursorHome", BK_DO_HOME, false, false},
    {"CursorHomeSelect", BK_DO_HOME, true, false},
    {"CursorEnd", BK_DO_END, false, false},
    {"CursorEndSelect", BK_DO_END, true, false},
    {"CursorLineStart", BK_DO_LINE_START, false, false},
    {"CursorLineEnd", BK_DO_LINE_END, false, false},
    {"CursorLineEndSelect", BK_DO_LINE_END, true, false},
    {"CursorTop", BK_DO_TOP, false, false},
    {"CursorBottom", BK_DO_BOTTOM, false, false},
    {"CancelSelection", BK_DO_CANCEL, false, false},
    {"RemoveSecondaryCursors", BK_DO_ONE_CURSOR, false, false},
    {"CursorColumnSelectLeft", BK_DO_COLUMN_LEFT, false, false},
    {"CursorColumnSelectRight", BK_DO_COLUMN_RIGHT, false, false},
    {"CursorColumnSelectUp", BK_DO_COLUMN_UP, false, false},
    {"CursorColumnSelectDown", BK_DO_COLUMN_DOWN, false, false},
    {"MoveTo", BK_DO_MOVE_TO, false, false},
    {"MoveToSelect", BK_DO_MOVE_TO, true, false},
    {"LineSelect", BK_DO_LINE_SELECT, false, false},
    {"LineSelectDrag", BK_DO_LINE_SELECT, true, false},
    {"WordSelect", BK_DO_WORD_SELECT, false, false},
    {"WordSelectDrag", BK_DO_WORD_SELECT, true, false},
    {"ColumnSelect", BK_DO_COLUMN_SELECT, false, false},
    {"addUp", BK_DO_ADD_UP, false, false},
    {"addDown", BK_DO_ADD_DOWN, false, false},
    {"type", BK_DO_TYPE, false, false},
    {"deleteLeft", BK_DO_DELETE_LEFT, false, false},
    {"deleteRight", BK_DO_DELETE_RIGHT, false, false},
};

static const named_command directions[] = {
    {"left", BK_DO_LEFT, false, false},
    {"right", BK_DO_RIGHT, false, false},
    {"up", BK_DO_UP, false, false},
    {"down", BK_DO_DOWN, false, false},
    {"prevBlankLine", BK_DO_BLANK_BEFORE, false, false},
    {"nextBlankLine", BK_DO_BLANK_AFTER, false, false},
    {"wrappedLineStart", BK_DO_ROW_START, false, false},
    {"wrappedLineFirstNonWhitespaceCharacter", BK_DO_ROW_FIRST_TEXT, false, false},
    {"wrappedLineColumnCenter", BK_DO_ROW_CENTER, false, false},
    {"wrappedLineEnd", BK_DO_ROW_END, false, false},
    {"wrappedLineLastNonWhitespaceCharacter", BK_DO_ROW_LAST_TEXT, false, false},
    {"viewPortTop", BK_DO_SCREEN_TOP, false, false},
    {"viewPortCenter", BK_DO_SCREEN_CENTER, false, false},
    {"viewPortBottom", BK_DO_SCREEN_BOTTOM, false, false},
    {"viewPortIfOutside", BK_DO_SCREEN_INSIDE, false, false},
};

static const named_command *command_find(
    const view *self, uint32_t node, const named_command *list, uint32_t list_count) {
    for (uint32_t index = 0; index < list_count; index += 1) {
        if (json_is_text(&self->record, node, list[index].name)) return &list[index];
    }
    TEST_CHECK(false);
    return NULL;
}

static bk_do move_read(const view *self, uint32_t step) {
    const named_command *found = command_find(self, json_item(&self->record, step, 1), directions,
        sizeof(directions) / sizeof(directions[0]));
    bk_do command = {.kind = found->kind,
        .by = BK_BY_LINE,
        .count = number_at(self, step, 3),
        .is_selecting = flag_at(self, step, 4)};
    const uint32_t by = json_item(&self->record, step, 2);
    if (self->record.nodes[by].kind == JSON_NULL) return command;
    if (json_is_text(&self->record, by, "wrappedLine")) command.by = BK_BY_ROW;
    if (json_is_text(&self->record, by, "foldedLine")) command.by = BK_BY_FOLD;
    if (json_is_text(&self->record, by, "halfLine")) {
        command.kind = command.kind == BK_DO_LEFT ? BK_DO_LEFT_HALF : BK_DO_RIGHT_HALF;
    }
    return command;
}

static bk_do command_read(view *self, uint32_t step) {
    static char text[TEXT_MAX];
    const uint32_t name = json_item(&self->record, step, 0);
    if (json_is_text(&self->record, name, "CursorMove")) return move_read(self, step);
    const named_command *found = command_find(
        self, name, commands, sizeof(commands) / sizeof(commands[0]));
    bk_do command = {.kind = found->kind, .is_selecting = found->is_selecting, .count = 1};
    if (found->is_page) command.count = self->editor.settings.page_size;
    const bk_do_kind kind = found->kind;
    if (kind == BK_DO_ADD_UP || kind == BK_DO_ADD_DOWN) {
        command.by = flag_at(self, step, 1) ? BK_BY_LINE : BK_BY_ROW;
    }
    if (kind == BK_DO_TYPE) {
        command.text = (const uint8_t *)text;
        command.is_keyboard = true;
        command.text_bytes = text_read(self, json_item(&self->record, step, 1), text, sizeof(text));
    }
    if (kind == BK_DO_MOVE_TO || kind == BK_DO_LINE_SELECT || kind == BK_DO_WORD_SELECT ||
        kind == BK_DO_COLUMN_SELECT) {
        const bk_spot seen = {
            .line = {number_at(self, step, 3)}, .column = number_at(self, step, 4)};
        const bk_rows *rows = &self->rows.rows;
        rows->measure(rows->context, number_at(self, step, 1), UINT32_MAX);
        command.spot = rows->to_text(rows->context, seen, &command.aside);
        TEST_CHECK(command.spot.line.at == number_at(self, step, 1));
        TEST_CHECK(command.spot.column == number_at(self, step, 2));
    }
    if (kind == BK_DO_COLUMN_SELECT) {
        command.visible = number_at(self, step, 5);
        command.is_continuing = flag_at(self, step, 6);
    }
    return command;
}

// Whether the lines that the list hides are the ones that are hidden now.
static bool is_hidden_now(const view *self, uint32_t list, uint32_t lines) {
    uint32_t index = 0;
    for (uint32_t at = 0; at < lines; at += 1) {
        uint32_t item = json_item(&self->record, list, index);
        if (item != JSON_NONE && at >= number_at(self, item, 0) + number_at(self, item, 1)) {
            index += 1;
            item = json_item(&self->record, list, index);
        }
        const bool is_hidden = item != JSON_NONE && at >= number_at(self, item, 0);
        if (is_hidden == bk_projection_is_seen(&self->projection, (bk_line){at})) return false;
    }
    return true;
}

static void hide_all(view *self, uint32_t list) {
    const bk_reader reader = bk_document_reader(self->document);
    if (is_hidden_now(self, list, bk_line_count(&reader))) return;
    TEST_CHECK(bk_projection_show(&self->projection, (bk_line){0}, bk_line_count(&reader),
                   BK_HIDDEN_BY_APP) == BK_OK);
    for (uint32_t index = 0; json_item(&self->record, list, index) != JSON_NONE; index += 1) {
        const uint32_t item = json_item(&self->record, list, index);
        const bk_line first = {number_at(self, item, 0)};
        TEST_CHECK(bk_projection_hide(&self->projection, first, number_at(self, item, 1),
                       BK_HIDDEN_BY_APP) == BK_OK);
    }
}

// Checking ---------------------------------------------------------------------------------------

static void state_of(const bk_cursor *cursor, const bk_cursor *seen, int32_t *state) {
    const bk_spot spots[] = {cursor->start_first, cursor->start_last, cursor->place,
        seen->start_first, seen->start_last, seen->place};
    for (uint32_t index = 0; index < 6; index += 1) {
        const size_t at = (size_t)2 * index;
        state[at] = (int32_t)spots[index].line.at;
        state[at + 1U] = (int32_t)spots[index].column;
    }
    state[12] = cursor->start_leftover;
    state[13] = cursor->leftover;
    state[14] = (int32_t)cursor->start_kind;
}

static bool cursor_is(view *self, const bk_cursor *cursor, uint32_t wanted) {
    const bk_reader reader = bk_document_reader(self->document);
    const bk_moves moves = {.reader = &reader, .rows = &self->rows.rows, .tab_size = 4};
    const bk_cursor seen = bk_moves_to_rows(&moves, cursor);
    int32_t state[STATE_NUMBERS];
    state_of(cursor, &seen, state);
    for (uint32_t index = 0; index < STATE_NUMBERS; index += 1) {
        if (state[index] != number(self, json_item(&self->record, wanted, index))) return false;
    }
    return true;
}

// The side where Monaco has a place of the text, from the numbers of its row.
static uint32_t side_find(const view *self, bk_spot spot, uint32_t wanted, uint32_t at) {
    const bk_rows *rows = &self->rows.rows;
    for (uint32_t aside = 0; aside < 512; aside += 1) {
        const bk_spot seen = rows->of_text(rows->context, spot, aside);
        if (seen.line.at == number_at(self, wanted, at) &&
            seen.column == number_at(self, wanted, at + 1U)) {
            return aside;
        }
    }
    return 0;
}

static void cursor_print(view *self, const bk_cursor *cursor, uint32_t wanted, uint32_t step) {
    const bk_reader reader = bk_document_reader(self->document);
    const bk_moves moves = {.reader = &reader, .rows = &self->rows.rows, .tab_size = 4};
    const bk_cursor seen = bk_moves_to_rows(&moves, cursor);
    int32_t state[STATE_NUMBERS];
    state_of(cursor, &seen, state);
    (void)fprintf(stderr, "seed %d, step %u\n  got     ", number(self, member(self, "seed")), step);
    for (uint32_t index = 0; index < STATE_NUMBERS; index += 1) {
        (void)fprintf(stderr, " %d", state[index]);
    }
    for (uint32_t row = 0; row < bk_moves_line_count(&moves) && row < 40; row += 1) {
        char text[256];
        const bk_view_row seen_row = bk_projection_row(&self->projection, row);
        const uint32_t bytes = bk_row_text_copy(
            &self->projection, &seen_row, (uint8_t *)text, sizeof(text));
        (void)fprintf(stderr, "\n  row %u, line %u, %u blanks: |%.*s|", row, seen_row.line,
            bk_moves_blanks(&moves, (bk_line){row}), (int)bytes, text);
    }
    const json_node *node = &self->record.nodes[wanted];
    (void)fprintf(stderr, "\n  expected %.*s\n", (int)(node->end - node->start),
        &self->record.text[node->start]);
}

// Only where the rows are may change. A place that was at the end of a row stays there, while
// Monaco keeps the number of the row and may go to the other side: `docs/DIVERGENCES.md`.
static void cursors_check(view *self, uint32_t list, uint32_t step, bool is_only_rows) {
    const bk_rows *rows = &self->rows.rows;
    rows->measure(rows->context, 0, UINT32_MAX);
    bk_cursors *cursors = &self->editor.cursors;
    if (self->record.nodes[list].count != cursors->count) {
        (void)fprintf(stderr, "seed %d, step %u: %u cursors\n", number(self, member(self, "seed")),
            step, cursors->count);
        TEST_CHECK(false);
    }
    for (uint32_t index = 0; index < cursors->count; index += 1) {
        bk_cursor *cursor = &cursors->cursors[index];
        const uint32_t wanted = json_item(&self->record, list, index);
        if (cursor_is(self, cursor, wanted)) continue;
        if (is_only_rows) {
            cursor->first_aside = side_find(self, cursor->start_first, wanted, 6);
            cursor->last_aside = side_find(self, cursor->start_last, wanted, 8);
            cursor->aside = side_find(self, cursor->place, wanted, 10);
            self->others += 1;
        }
        if (cursor_is(self, cursor, wanted)) continue;
        cursor_print(self, cursor, wanted, step);
        TEST_CHECK(false);
    }
}

static void session_play(view *self) {
    static char text[TEXT_MAX];
    view_open(self);
    const uint32_t steps = member(self, "steps");
    bool is_only_rows = false;
    for (uint32_t at = 0; json_item(&self->record, steps, at) != JSON_NONE; at += 1) {
        const uint32_t step = json_item(&self->record, steps, at);
        const uint32_t name = json_item(&self->record, step, 0);
        const uint32_t first = json_item(&self->record, step, 1);
        if (json_is_text(&self->record, name, "cursors")) {
            cursors_check(self, first, at, is_only_rows);
        } else if (json_is_text(&self->record, name, "text")) {
            const bk_reader reader = bk_document_reader(self->document);
            const uint32_t bytes = text_read(self, first, text, sizeof(text));
            if (bk_reader_end(&reader).of[BK_SUM_BYTES] != bytes) {
                static char got[TEXT_MAX];
                got[bk_reader_copy(&reader, (bk_byte){0}, (uint8_t *)got, TEXT_MAX - 1U)] = '\0';
                (void)fprintf(stderr, "seed %d, step %u: got %s\n",
                    number(self, member(self, "seed")), at, got);
            }
            app_text_check(&reader, text);
        } else if (json_is_text(&self->record, name, "seen")) {
            screen = (bk_rows_screen){
                .first = number_at(self, step, 1), .last = number_at(self, step, 2)};
        } else if (json_is_text(&self->record, name, "hide")) {
            hide_all(self, first);
            is_only_rows = true;
        } else if (json_is_text(&self->record, name, "wrap")) {
            const uint64_t row_width = (uint64_t)number(self, first) * NARROW;
            if (row_width != rules.row_width) {
                rules.row_width = row_width;
                bk_projection_rules_set(&self->projection, &rules);
            }
            is_only_rows = true;
        } else if (!json_is_text(&self->record, name, "scroll")) {
            const bk_do command = command_read(self, step);
            const bk_done done = bk_editor_do(&self->editor, &command);
            TEST_CHECK(done.result == BK_OK || done.result == BK_NOTHING_TO_DO);
            is_only_rows = false;
        }
    }
    view_close(self);
}

static void the_sessions_of_monaco(void) {
    static view self;
    static char before[TEXT_MAX];
    static char after[TEXT_MAX];
    // Many more, which are not in the repository.
    const char *other = getenv("BLINKY_VIEW_SESSIONS");
    FILE *file = fopen(
        other == NULL ? TEST_PARITY_FOLDER "/recorded/view-sessions.jsonl" : other, "rb");
    TEST_CHECK(file != NULL);
    TEST_CHECK(line_read(&self, file));
    const uint32_t before_bytes = text_read(&self, member(&self, "before"), before, TEXT_MAX);
    const uint32_t after_bytes = text_read(&self, member(&self, "after"), after, TEXT_MAX);
    rules = (bk_line_rules){
        .widths = {.narrow = NARROW, .wide = 2U * NARROW, .control = NARROW, .tab_size = 4}};
    TEST_CHECK(bk_wrapping_letters_set(&rules.letters, (const uint8_t *)before, before_bytes,
                   (const uint8_t *)after, after_bytes) == BK_OK);
    uint32_t sessions = 0;
    while (line_read(&self, file)) {
        session_play(&self);
        sessions += 1;
    }
    TEST_CHECK(fclose(file) == 0);
    TEST_CHECK(sessions >= 408);
    (void)printf("%u sessions, %u cursors on another side\n", sessions, self.others);
}

static void small_open(view *self, const char *text, uint64_t row_width) {
    self->memory = (app_memory){.allocations = 0};
    self->document = app_document(&self->memory, text, 1U << 17U);
    bk_arena arena = bk_arena_open(memory_of_view, sizeof(memory_of_view));
    const bk_projection_limits limits = {
        .spans_max = 64, .zones_max = 1, .tall_max = 1, .hints_max = 1, .hint_text_max = 64};
    self->projection = bk_projection_create(&arena, &limits);
    rules = (bk_line_rules){
        .widths = {.narrow = NARROW, .wide = 2U * NARROW, .control = NARROW, .tab_size = 4},
        .row_width = row_width};
    TEST_CHECK(bk_projection_attach(&self->projection, self->document, &rules) == BK_OK);
    self->editor = editor_create(self, &arena, 2, false);
    bk_cursor_rows_open(&self->rows, &self->projection, NULL);
    bk_editor_rows_set(&self->editor, &self->rows.rows);
}

static bk_spot small_do(view *self, bk_do_kind kind, bk_result wanted) {
    const bk_do command = {.kind = kind, .count = 1};
    TEST_CHECK(bk_editor_do(&self->editor, &command).result == wanted);
    TEST_CHECK(self->editor.cursors.count == 1);
    return self->editor.cursors.cursors[0].place;
}

// Without the width of a letter nobody knows the rows, so the command waits and nothing changes.
static void a_command_waits_for_the_widths(void) {
    static view self;
    static alignas(BK_ARENA_ALIGNMENT_BYTES_MAX) uint8_t memory_of_widths[16384];
    small_open(&self, "aaaaaa", 0);
    bk_arena arena = bk_arena_open(memory_of_widths, sizeof(memory_of_widths));
    bk_widths letter_widths = bk_widths_create(&arena, 64);
    rules.row_width = 100;
    rules.letter_widths = &letter_widths;
    bk_projection_rules_set(&self.projection, &rules);
    TEST_CHECK(small_do(&self, BK_DO_DOWN, BK_NEEDS_WIDTHS).column == 0);
    TEST_CHECK(small_do(&self, BK_DO_DOWN, BK_NEEDS_WIDTHS).column == 0);
    const bk_letter_width letter = {.text = "a", .bytes = 1, .width = 50};
    TEST_CHECK(bk_projection_widths_set(&self.projection, &letter, 1) == BK_OK);
    // Two letters for each row.
    TEST_CHECK(small_do(&self, BK_DO_DOWN, BK_OK).column == 2);
    TEST_CHECK(small_do(&self, BK_DO_DOWN, BK_OK).column == 4);
    view_close(&self);
}

// The end of a row and the start of the next one are the same place of the text.
static void an_end_of_a_row_is_not_the_start_of_the_next(void) {
    static view self;
    small_open(&self, "aaaaaaaa", (uint64_t)4 * NARROW);
    TEST_CHECK(small_do(&self, BK_DO_ROW_END, BK_OK).column == 4);
    TEST_CHECK(self.editor.cursors.cursors[0].aside == 1);
    TEST_CHECK(small_do(&self, BK_DO_ROW_START, BK_OK).column == 0);
    TEST_CHECK(small_do(&self, BK_DO_DOWN, BK_OK).column == 4);
    TEST_CHECK(self.editor.cursors.cursors[0].aside == 0);
    TEST_CHECK(small_do(&self, BK_DO_ROW_END, BK_OK).column == 8);
    // Without a scroll, every row is on the screen.
    const bk_rows_screen all = self.rows.rows.screen(self.rows.rows.context);
    TEST_CHECK(all.first == 0 && all.last == 1);
    view_close(&self);
}

// Rows of one letter, ten of them on the screen, which starts at the fifth one.
static void the_screen_is_what_the_scroll_says(void) {
    static view self;
    static alignas(BK_ARENA_ALIGNMENT_BYTES_MAX) uint8_t memory_of_scroll[4096];
    small_open(&self, "a\nb\nc\nd\ne\nf\ng\nh\ni\nj\nk\nl\nm\nn\no\np\nq\nr\ns\nt", 0);
    bk_vertical_row_height_set(&self.projection, 10);
    bk_arena arena = bk_arena_open(memory_of_scroll, sizeof(memory_of_scroll));
    bk_scroll scroll = bk_scroll_create(&arena);
    const bk_scroll_options options = {.width = 100, .height = 100};
    bk_scroll_attach(&scroll, &self.projection, &options);
    bk_scroll_top_set(&scroll, 50);
    bk_cursor_rows_open(&self.rows, &self.projection, &scroll);
    const bk_rows_screen seen = self.rows.rows.screen(self.rows.rows.context);
    TEST_CHECK(seen.first == 5 && seen.last == 14);
    const bk_do_kind kinds[] = {BK_DO_SCREEN_TOP, BK_DO_SCREEN_BOTTOM, BK_DO_SCREEN_CENTER};
    const uint32_t lines[] = {5, 14, 10};
    for (uint32_t at = 0; at < 3; at += 1) {
        (void)small_do(&self, kinds[at], BK_OK);
        TEST_CHECK(self.editor.cursors.cursors[0].place.line.at == lines[at]);
    }
    // From outside, to the closest row of the screen. As in Monaco, the last one is outside.
    (void)small_do(&self, BK_DO_BOTTOM, BK_OK);
    (void)small_do(&self, BK_DO_SCREEN_INSIDE, BK_OK);
    TEST_CHECK(self.editor.cursors.cursors[0].place.line.at == 13);
    (void)small_do(&self, BK_DO_TOP, BK_OK);
    (void)small_do(&self, BK_DO_SCREEN_INSIDE, BK_OK);
    TEST_CHECK(self.editor.cursors.cursors[0].place.line.at == 5);
    bk_scroll_detach(&scroll);
    view_close(&self);
}

// A page is much longer than what is measured at once, and until then each line counts as one row
// and not as two. The number of the row where it ends changes, so the command has to run again.
static void a_long_page_over_lines_that_nobody_measured(void) {
    static view self;
    static char text[64001];
    for (uint32_t at = 0; at < 64000; at += 1) text[at] = at % 8U == 7U ? '\n' : 'x';
    for (uint32_t is_up = 0; is_up < 2; is_up += 1) {
        small_open(&self, text, 4U * (uint64_t)NARROW);
        self.editor.settings.page_size = 5000;
        const bk_do middle = {.kind = BK_DO_MOVE_TO, .spot = {.line = {4000}, .column = 0}};
        TEST_CHECK(bk_editor_do(&self.editor, &middle).result == BK_OK);
        const bk_do page = {
            .kind = is_up == 1 ? BK_DO_COLUMN_UP : BK_DO_COLUMN_DOWN, .is_paged = true};
        TEST_CHECK(bk_editor_do(&self.editor, &page).result == BK_OK);
        // 5,000 rows are 2,500 lines.
        TEST_CHECK(self.editor.column_select.from.line.at == 4000);
        TEST_CHECK(self.editor.column_select.to.line.at == (is_up == 1 ? 1500U : 6500U));
        view_close(&self);
    }
}

// Only the arrows are turned around, and only in a line that goes from right to left, as in Monaco.
static void the_arrows_in_a_line_from_right_to_left(void) {
    static view self;
    static alignas(BK_ARENA_ALIGNMENT_BYTES_MAX) uint8_t memory_of_order[4096];
    small_open(&self, "\xD7\x90\xD7\x91 cd\nab \xD7\x90\xD7\x91\n", 0);
    bk_arena arena = bk_arena_open(memory_of_order, sizeof(memory_of_order));
    bk_row_order order = bk_row_order_create(&arena, 64);
    const bk_row_order_rules by_text = {
        .direction = BK_ROW_BY_TEXT, .row_bytes_max = 64, .width = 1000};
    bk_row_order_start(&order, &self.projection, &by_text);
    self.rows.order = &order;
    const bk_cursor *cursor = &self.editor.cursors.cursors[0];
    const bk_do left = {.kind = BK_DO_LEFT};
    const bk_do right = {.kind = BK_DO_RIGHT};
    TEST_CHECK(bk_editor_do(&self.editor, &left).result == BK_OK);
    TEST_CHECK(cursor->place.column == 2);
    const bk_do three = {.kind = BK_DO_LEFT, .count = 3, .is_selecting = true};
    TEST_CHECK(bk_editor_do(&self.editor, &three).result == BK_OK);
    TEST_CHECK(cursor->start_first.column == 2 && cursor->place.column == 6);
    TEST_CHECK(bk_editor_do(&self.editor, &right).result == BK_OK);
    TEST_CHECK(cursor->place.column == 2);
    // The ends of the line, half of it and the words are the ones of the text.
    TEST_CHECK(bk_editor_do(&self.editor, &(bk_do){.kind = BK_DO_END}).result == BK_OK);
    TEST_CHECK(cursor->place.column == 7);
    TEST_CHECK(bk_editor_do(&self.editor, &(bk_do){.kind = BK_DO_LEFT_HALF}).result == BK_OK);
    TEST_CHECK(cursor->place.column == 4);
    // Past its end is the line of below, which goes to the right.
    TEST_CHECK(bk_editor_do(&self.editor, &(bk_do){.kind = BK_DO_END}).result == BK_OK);
    TEST_CHECK(bk_editor_do(&self.editor, &left).result == BK_OK);
    TEST_CHECK(cursor->place.line.at == 1 && cursor->place.column == 0);
    TEST_CHECK(bk_editor_do(&self.editor, &right).result == BK_OK);
    TEST_CHECK(cursor->place.line.at == 1 && cursor->place.column == 1);
    self.rows.order = NULL;
    view_close(&self);
}

static void random_steps_need_no_measures(void) {
    static uint8_t actions[ACTIONS];
    for (uint32_t seed = 0; seed < 10; seed += 1) {
        test_random random = {.state = seed};
        for (uint32_t at = 0; at < ACTIONS; at += 1) {
            actions[at] = (uint8_t)(test_random_next(&random) >> 8U);
        }
        cursor_rows_model_run(actions, ACTIONS, NULL);
    }
}

int main(void) {
    static const test_case cases[] = {
        TEST_CASE(the_sessions_of_monaco),
        TEST_CASE(a_command_waits_for_the_widths),
        TEST_CASE(an_end_of_a_row_is_not_the_start_of_the_next),
        TEST_CASE(the_screen_is_what_the_scroll_says),
        TEST_CASE(a_long_page_over_lines_that_nobody_measured),
        TEST_CASE(the_arrows_in_a_line_from_right_to_left),
        TEST_CASE(random_steps_need_no_measures),
    };
    return test_run(cases, sizeof(cases) / sizeof(cases[0]));
}

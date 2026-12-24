#include "view/cursor_rows_model.h"

#include "base/arena.h"
#include "base/result.h"
#include "base/units.h"
#include "edit/cursor.h"
#include "edit/cursors.h"
#include "edit/editor.h"
#include "edit/rows.h"
#include "test.h"
#include "text/app.h"
#include "text/blocks.h"
#include "text/document.h"
#include "text/graphemes.h"
#include "text/marks.h"
#include "text/positions.h"
#include "text/reader.h"
#include "view/cursor_rows.h"
#include "view/hints.h"
#include "view/line_rows.h"
#include "view/line_walk.h"
#include "view/model_counts.h"
#include "view/projection.h"
#include "view/scroll.h"
#include "view/spans.h"
#include "view/vertical.h"
#include "view/wrapping.h"

#include <stdalign.h>
#include <stdbool.h>
#include <stddef.h>
#include <stdint.h>
#include <string.h>

#define NARROW 10U
#define CURSORS_MAX 8U
#define TEXT_MAX 4096U
#define COLUMN_LINES_MAX 200U
#define LONG_BYTES 50000U // Many times what is measured at once.
#define VIEW_BYTES (2U << 20U)

typedef struct model_view {
    bk_projection projection;
    bk_scroll scroll;
    bk_cursor_rows rows;
    bk_editor editor;
} model_view;

typedef struct model {
    app_memory memory;
    bk_document *document;
    model_view known; // Every line of it is measured.
    model_view lazy;
    bk_line_rules rules;
    const uint8_t *actions;
    uint32_t action_bytes;
    uint32_t at;
    model_counts *counts;
} model;

static alignas(BK_ARENA_ALIGNMENT_BYTES_MAX) uint8_t memory_of_views[2][VIEW_BYTES];

static const char *const texts[] = {"", "a", "word word ", "\n", "\t", "    ", "\xc3\xa9",
    "\xe6\xbc\xa2\xe5\xad\x97", "\xf0\x9f\x91\x8d\xf0\x9f\x8f\xbd", "long_name(long_name)", "\n\n",
    "\ta b\n  c"};
#define TEXTS_COUNT ((uint32_t)(sizeof(texts) / sizeof(texts[0])))

static uint32_t byte_next(model *self) {
    if (self->at >= self->action_bytes) return 0;
    const uint32_t value = self->actions[self->at];
    self->at += 1;
    return value;
}

static uint32_t number_next(model *self, uint32_t count) {
    TEST_CHECK(count > 0);
    uint32_t high = byte_next(self);
    if (count > 65536U) high = (high << 8U) | byte_next(self);
    return ((high << 8U) | byte_next(self)) % count;
}

static uint32_t bytes_of(const model *self) {
    const bk_reader reader = bk_document_reader(self->document);
    return bk_reader_end(&reader).of[BK_SUM_BYTES];
}

static uint32_t place_next(model *self) {
    uint32_t at = number_next(self, bytes_of(self) + 1U);
    const bk_reader reader = bk_document_reader(self->document);
    while (!bk_reader_is_place(&reader, at)) at -= 1;
    return bk_grapheme_start(&reader, (bk_byte){at}).at;
}

static bk_spot spot_next(model *self) {
    const uint32_t at = place_next(self);
    const bk_reader reader = bk_document_reader(self->document);
    const uint32_t line = bk_reader_place(&reader, (bk_byte){at}).of[BK_SUM_BREAKS];
    const uint32_t start = bk_line_start(&reader, (bk_line){line}).of[BK_SUM_BYTES];
    return (bk_spot){.line = {line}, .column = at - start};
}

static void view_open(model *self, model_view *view, uint8_t *memory) {
    bk_arena arena = bk_arena_open(memory, VIEW_BYTES);
    const bk_projection_limits limits = {.spans_max = 512,
        .zones_max = 2,
        .tall_max = 2,
        .hints_max = 8,
        .hint_text_max = 512,
        // Lines in parts, with all of them always right.
        .long_lines = {.parts_max = 16,
            .part_bytes = 32,
            .line_bytes = 48,
            .exact_bytes = 1U << 20U,
            .step_rows = 8}};
    view->projection = bk_projection_create(&arena, &limits);
    view->scroll = bk_scroll_create(&arena);
    TEST_CHECK(bk_projection_attach(&view->projection, self->document, &self->rules) == BK_OK);
    bk_vertical_row_height_set(&view->projection, NARROW);
    const bk_scroll_options screen = {.width = 1000, .height = 6U * NARROW};
    TEST_CHECK(bk_scroll_attach(&view->scroll, &view->projection, &screen) == BK_OK);
    const bk_editor_options options = {.document = self->document,
        .cursors_max = CURSORS_MAX,
        .edits_max = 16,
        .text_bytes_max = 1024,
        .undo_groups_max = 8,
        .undo_selections_max = 16,
        .line_bytes_max = 1024,
        .pattern_ways_max = 1024,
        .pattern_marks_words = 256,
        .closed_max = 4,
        .compose_bytes_max = 64,
        .settings = {.tab_size = 4,
            .indent_size = 4,
            .cursors_limit = CURSORS_MAX,
            .page_size = 3,
            .is_sticky_tab_stops = (self->rules.row_width & 16U) != 0,
            .is_merging_overlaps = true}};
    view->editor = bk_editor_create(&arena, &options);
    bk_cursor_rows_open(&view->rows, &view->projection, &view->scroll);
    bk_editor_rows_set(&view->editor, &view->rows.rows);
}

static void view_close(model_view *view) {
    bk_editor_leave(&view->editor);
    bk_scroll_detach(&view->scroll);
    bk_projection_detach(&view->projection);
}

static void rules_next(model *self) {
    static const uint32_t columns[] = {0, 1, 4, 9, 17, 40};
    self->rules.row_width = (uint64_t)columns[byte_next(self) % 6U] * NARROW;
    self->rules.indent = (bk_wrapping_indent)(byte_next(self) % 4U);
}

static bool cursor_is_same(const bk_cursor *a, const bk_cursor *b) {
    return bk_spot_is_same(a->start_first, b->start_first) &&
           bk_spot_is_same(a->start_last, b->start_last) && bk_spot_is_same(a->place, b->place) &&
           a->start_leftover == b->start_leftover && a->leftover == b->leftover &&
           a->start_kind == b->start_kind && a->first_aside == b->first_aside &&
           a->last_aside == b->last_aside && a->aside == b->aside;
}

// Each place is in a row, and from there it goes back to the same place and the same side.
static void place_check(const model_view *view, bk_spot spot, uint32_t aside) {
    const bk_rows *rows = &view->rows.rows;
    const bk_spot seen = rows->of_text(rows->context, spot, aside);
    TEST_CHECK(seen.line.at < rows->count(rows->context));
    TEST_CHECK(seen.column <= rows->row(rows->context, seen.line.at).bytes);
    const bk_line line = spot.line;
    if (!bk_projection_is_seen(&view->projection, line)) return;
    uint32_t back_aside = 0;
    const bk_spot back = rows->to_text(rows->context, seen, &back_aside);
    TEST_CHECK(bk_spot_is_same(back, spot));
    TEST_CHECK(bk_spot_is_same(rows->of_text(rows->context, back, back_aside), seen));
}

static void check(model *self) {
    const bk_cursors *known = &self->known.editor.cursors;
    const bk_cursors *lazy = &self->lazy.editor.cursors;
    TEST_CHECK(known->count == lazy->count);
    for (uint32_t index = 0; index < known->count; index += 1) {
        TEST_CHECK(cursor_is_same(&known->cursors[index], &lazy->cursors[index]));
        const bk_cursor *cursor = &known->cursors[index];
        place_check(&self->known, cursor->start_first, cursor->first_aside);
        place_check(&self->known, cursor->start_last, cursor->last_aside);
        place_check(&self->known, cursor->place, cursor->aside);
    }
    model_counts_add(self->counts, "compared: cursors", known->count);
}

static void hint_next(model *self) {
    static const char *const hints[] = {"i", ": int", "a longer hint ", "\xe6\xbc\xa2"};
    const uint32_t at = place_next(self);
    const char *text = hints[byte_next(self) % 4U];
    const bk_hint_options options = {.mark = {.range = {.start = at, .end = at}},
        .is_after = (byte_next(self) & 1U) != 0,
        .stops = (bk_hint_stops)(byte_next(self) % 4U),
        .text = (const uint8_t *)text,
        .text_bytes = (uint32_t)strlen(text)};
    bk_mark added;
    const bk_result result = bk_projection_hint_add(&self->known.projection, &options, &added);
    TEST_CHECK(bk_projection_hint_add(&self->lazy.projection, &options, &added) == result);
    TEST_CHECK(result == BK_OK || result == BK_LIMIT_REACHED);
}

static void hide_next(model *self) {
    const bk_reader reader = bk_document_reader(self->document);
    const uint32_t count = bk_line_count(&reader);
    const bk_line line = {number_next(self, count)};
    const uint32_t left = count - line.at;
    uint32_t lines = 1U + (byte_next(self) % 4U);
    if (lines > left) lines = left;
    bk_projection *known = &self->known.projection;
    bk_projection *lazy = &self->lazy.projection;
    if ((byte_next(self) & 1U) != 0) {
        TEST_CHECK(bk_projection_show(known, line, lines, BK_HIDDEN_BY_APP) == BK_OK);
        TEST_CHECK(bk_projection_show(lazy, line, lines, BK_HIDDEN_BY_APP) == BK_OK);
    } else {
        const bk_result result = bk_projection_hide(known, line, lines, BK_HIDDEN_BY_APP);
        TEST_CHECK(bk_projection_hide(lazy, line, lines, BK_HIDDEN_BY_APP) == result);
        TEST_CHECK(result == BK_OK || result == BK_INVALID);
    }
}

static void edit_next(model *self) {
    const uint32_t a = place_next(self);
    const uint32_t b = place_next(self);
    const uint32_t start = a < b ? a : b;
    uint32_t end = a < b ? b : a;
    const uint32_t bytes = bytes_of(self);
    // A short text stays between two sizes, and a long one stays long.
    if (end - start > 24U && (bytes < TEXT_MAX / 2U || bytes > TEXT_MAX * 2U)) end = start;
    app_edit(self->document, start, end, texts[byte_next(self) % TEXTS_COUNT]);
    bk_editor_follow(&self->known.editor);
    bk_editor_follow(&self->lazy.editor);
}

// Both screens go to the same place of the text.
static void scroll_next(model *self) {
    static const bk_scroll_kind kinds[] = {BK_SCROLL_TOP, BK_SCROLL_CENTER, BK_SCROLL_BOTTOM};
    const uint32_t at = place_next(self);
    const bk_scroll_target target = {
        .range = {.start = at, .end = at}, .kind = kinds[byte_next(self) % 3U], .is_minimal = true};
    bk_scroll_reveal(&self->known.scroll, &target);
    bk_scroll_reveal(&self->lazy.scroll, &target);
}

static bool is_by_columns(bk_do_kind kind) {
    return kind >= BK_DO_COLUMN_SELECT && kind <= BK_DO_COLUMN_DOWN;
}

// A command of column selection goes over every row between both ends. In a long text they are
// close, which leaves time for other steps.
static void columns_near(model *self, bk_do *command) {
    const bk_cursors *cursors = &self->known.editor.cursors;
    const bk_cursor *cursor = &cursors->cursors[0];
    const uint32_t from = cursor->start_first.line.at;
    const uint32_t line = cursor->place.line.at;
    const uint32_t lines = from < line ? line - from : from - line;
    if (command->kind != BK_DO_COLUMN_SELECT) {
        if (lines > COLUMN_LINES_MAX) command->kind = BK_DO_CANCEL;
        return;
    }
    const uint32_t there = command->spot.line.at;
    const uint32_t far = there < line ? line - there : there - line;
    if (far <= COLUMN_LINES_MAX && lines <= COLUMN_LINES_MAX) return;
    command->spot = (bk_spot){.line = cursor->place.line, .column = 0};
    command->is_continuing = false;
}

static void command_next(model *self) {
    // The moves, and then the ones of the screen.
    uint32_t kind = byte_next(self) % ((uint32_t)BK_DO_ONE_CURSOR + 5U);
    if (kind > (uint32_t)BK_DO_ONE_CURSOR) {
        kind = (uint32_t)BK_DO_SCREEN_TOP + (kind - (uint32_t)BK_DO_ONE_CURSOR - 1U);
    }
    bk_do command = {.kind = (bk_do_kind)kind};
    const uint32_t flags = byte_next(self);
    command.is_selecting = (flags & 1U) != 0;
    command.is_continuing = (flags & 2U) != 0;
    command.by = (bk_move_by)((flags >> 2U) % 3U);
    command.count = (flags >> 4U) % 8U;
    command.visible = byte_next(self) % 48U;
    command.spot = spot_next(self);
    if (is_by_columns(command.kind)) columns_near(self, &command);
    const bk_rows *rows = &self->known.rows.rows;
    rows->measure(rows->context, 0, UINT32_MAX);
    const uint32_t row = rows->of_text(rows->context, command.spot, 0).line.at;
    const bk_spot at_end = {.line = {row}, .column = rows->row(rows->context, row).bytes};
    if ((flags & 128U) != 0 && bk_projection_is_seen(&self->known.projection, command.spot.line)) {
        command.spot = rows->to_text(rows->context, at_end, &command.aside);
    }
    const bk_done known = bk_editor_do(&self->known.editor, &command);
    const bk_done lazy = bk_editor_do(&self->lazy.editor, &command);
    TEST_CHECK(known.result == lazy.result);
    TEST_CHECK(known.result == BK_OK || known.result == BK_NOTHING_TO_DO);
}

// Lines of every length, some of them longer than a row and some empty.
static const char *text_long(void) {
    static char text[LONG_BYTES + 32U];
    uint32_t bytes = 0;
    test_random random = {.state = 11};
    while (bytes < LONG_BYTES) {
        const uint32_t chosen = test_random_next(&random) >> 8U;
        const char *added = chosen % 4U == 0 ? "\n" : texts[(chosen >> 4U) % TEXTS_COUNT];
        const size_t added_bytes = strlen(added);
        (void)memcpy(&text[bytes], added, added_bytes + 1U);
        bytes += (uint32_t)added_bytes;
    }
    return text;
}

static void action_run(model *self) {
    const uint32_t kind = byte_next(self) % 32U;
    const char *name = "action: a command of the editor";
    if (kind == 0) {
        name = "action: another width or indent";
        rules_next(self);
        bk_projection_rules_set(&self->known.projection, &self->rules);
        bk_projection_rules_set(&self->lazy.projection, &self->rules);
    } else if (kind == 1) {
        name = "action: a hint";
        hint_next(self);
    } else if (kind == 2) {
        name = "action: lines hidden or seen again";
        hide_next(self);
    } else if (kind == 3) {
        name = "action: another place on the screen";
        scroll_next(self);
    } else if (kind < 7) {
        name = "action: other text";
        edit_next(self);
    } else {
        command_next(self);
    }
    model_counts_add(self->counts, name, 1);
}

void cursor_rows_model_run(const uint8_t *actions, uint32_t action_bytes, model_counts *counts) {
    static model self;
    self = (model){.actions = actions, .action_bytes = action_bytes, .counts = counts};
    const bool is_long = (byte_next(&self) & 1U) != 0;
    const char *text = is_long ? text_long() : "word word\n\tlong_name\n\n  a b";
    self.document = app_document(&self.memory, text, 1U << 20U);
    self.rules = (bk_line_rules){.widths = {
                                     .narrow = NARROW,
                                     .wide = 2U * NARROW,
                                     .control = NARROW,
                                     .tab_size = 4,
                                 }};
    TEST_CHECK(bk_wrapping_letters_set(&self.rules.letters, (const uint8_t *)"(", 1,
                   (const uint8_t *)" \t)", 3) == BK_OK);
    rules_next(&self);
    view_open(&self, &self.known, memory_of_views[0]);
    view_open(&self, &self.lazy, memory_of_views[1]);
    while (self.at < action_bytes) {
        model_counts_step(counts);
        action_run(&self);
        check(&self);
    }
    view_close(&self.lazy);
    view_close(&self.known);
    TEST_CHECK(bk_document_destroy(self.document) == BK_OK);
    TEST_CHECK(self.memory.alive == 0);
}

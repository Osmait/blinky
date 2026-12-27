#include "view/frame_model.h"

#include "base/arena.h"
#include "base/result.h"
#include "base/units.h"
#include "blinky.h"
#include "blinky_grammars.h"
#include "edit/colours.h"
#include "edit/cursor.h"
#include "edit/rows.h"
#include "edit/tokens.h"
#include "language/bracket_find.h"
#include "language/bracket_pairs.h"
#include "language/given_tokens.h"
#include "rules/grammar.h"
#include "rules/language.h"
#include "rules/lexer.h"
#include "rules/names.h"
#include "test.h"
#include "text/app.h"
#include "text/blocks.h"
#include "text/document.h"
#include "text/edit.h"
#include "text/line_edits.h"
#include "text/marks.h"
#include "text/positions.h"
#include "text/reader.h"
#include "text/room.h"
#include "view/bracket_looks.h"
#include "view/decorations.h"
#include "view/frame.h"
#include "view/heights.h"
#include "view/hints.h"
#include "view/line_walk.h"
#include "view/long_lines.h"
#include "view/model_counts.h"
#include "view/model_fonts.h"
#include "view/projection.h"
#include "view/row_marks.h"
#include "view/row_order.h"
#include "view/row_pieces.h"
#include "view/row_text.h"
#include "view/scroll.h"
#include "view/spans.h"
#include "view/vertical.h"
#include "view/widths.h"
#include "view/wrapping.h"
#include "view/zone_place.h"

#include <stdalign.h>
#include <stdbool.h>
#include <stddef.h>
#include <stdint.h>
#include <string.h>

#define MODEL_TEXT_MAX 2500U
#define MODEL_LINES_MAX 400U
#define LINE_EDITS_MAX 40U
#define MODEL_EDIT_BYTES 4U // Of each one, at most.
#define MODEL_HINTS_MAX 8U
#define MODEL_ZONES_MAX 4U
#define MODEL_TALL_MAX 2U
#define MODEL_DECORATIONS_MAX 12U
#define MODEL_SELECTIONS_MAX 12U
#define MODEL_ROWS_MAX 64U
#define EXACT_BYTES 64U // Of a line with guesses.
#define MODEL_JOINED_MAX (MODEL_TEXT_MAX + (MODEL_HINTS_MAX * 32U))
#define MODEL_MEMORY_BYTES (7U << 20U)
#define MODEL_LETTERS_MAX 700U
#define NARROW MODEL_NARROW
// No decoration has these.
#define BRACKET_LOOK 500000U
#define BRACKET_LOOK_UNEXPECTED 499999U
#define ROW_HEIGHT 20U
#define MODEL_GIVEN_MAX 200U

typedef struct source {
    const uint8_t *bytes;
    uint32_t count;
    uint32_t at;
} source;

typedef struct model {
    app_memory memory;
    bk_languages *languages;
    bk_document *document;
    bk_projection projection;
    bk_scroll scroll;
    bk_decorations decorations;
    bk_colours colours;
    bk_colours slow;        // It colours the text from its start each time.
    bk_bracket_pairs pairs; // `bracket_find_test` has its own model of them.
    bk_tokens tokens;
    bk_bracket_looks brackets;
    bool has_brackets;
    bk_given given[BK_GIVEN_LAYERS]; // `given_tokens_test` has its own model of them.
    bool has_given[BK_GIVEN_LAYERS];
    uint32_t given_values; // Each token has its own.
    bk_frames frames;
    bk_frames again; // It never uses a row twice.
    bk_line_rules rules;
    bk_widths widths; // What the app said of its fonts, when it has them.
    uint32_t fonts;
    bk_scroll_options screen;
    bk_frame_options options;
    uint32_t language;
    uint32_t bytes;
    uint32_t lines;
    bk_mark hints[MODEL_HINTS_MAX];
    uint32_t hints_count;
    bk_mark zones[MODEL_ZONES_MAX];
    uint32_t zones_count;
    bk_mark tall[MODEL_TALL_MAX];
    uint32_t tall_count;
    bk_mark marks[MODEL_DECORATIONS_MAX];
    uint32_t marks_count;
    uint32_t looks; // Each decoration has its own, so it can be found.
    bk_selection selections[MODEL_SELECTIONS_MAX];
    uint32_t asides[MODEL_SELECTIONS_MAX];
    uint32_t selections_count;
    bk_affinity affinity;
    bool is_plain;
    bool has_guesses; // The rows of a long line are not the right ones at once.
    bool has_order;   // Rows in two directions are ordered.
    bk_row_order order;
    bk_row_order slow_order; // `row_order_test` has its own model of it.
    bk_row_direction direction;
    uint64_t places[2][MODEL_ROWS_MAX]; // Of the letters of each row of the two frames.
    model_counts *counts;
} model;

// A line with its hints, letter by letter.
typedef struct model_hint {
    uint32_t at;
    uint32_t bytes;
    uint32_t look;
    uint32_t width;
} model_hint;

typedef struct model_line {
    model_hint hints[MODEL_HINTS_MAX];
    uint32_t hints_count;
    uint32_t start;
    uint32_t end;
    uint32_t count;
    uint8_t text[MODEL_JOINED_MAX];
    uint32_t from[MODEL_JOINED_MAX]; // The byte of the text, or `UINT32_MAX` in a hint.
} model_line;

static alignas(BK_ARENA_ALIGNMENT_BYTES_MAX) uint8_t memory_of_model[MODEL_MEMORY_BYTES];
static model_line line_now;
static bk_token tokens_of_line[MODEL_TEXT_MAX + 1U];
static uint32_t tokens_of_line_count;

static uint32_t source_take(source *from, uint32_t limit) {
    TEST_CHECK(limit > 0);
    uint32_t value = 0;
    for (uint32_t step = 0; step < 2; step += 1) {
        const uint8_t byte = from->at < from->count ? from->bytes[from->at] : 0;
        value = (value << 8U) | byte;
        from->at += 1;
    }
    return value % limit;
}

static uint32_t letter_take(const model *self, source *from) {
    const bk_reader reader = bk_document_reader(self->document);
    uint32_t byte = source_take(from, self->bytes + 1U);
    while (!bk_reader_is_place(&reader, byte)) byte -= 1;
    return byte;
}

static bk_mark_range range_take(const model *self, source *from) {
    const uint32_t one = letter_take(self, from);
    const uint32_t kind = source_take(from, 4);
    uint32_t other = one;
    if (kind == 1) other = letter_take(self, from);
    if (kind > 1) {
        const bk_reader reader = bk_document_reader(self->document);
        other = one + source_take(from, 12);
        if (other > self->bytes) other = self->bytes;
        while (!bk_reader_is_place(&reader, other)) other -= 1;
    }
    return (bk_mark_range){.start = one < other ? one : other, .end = one < other ? other : one};
}

// The slow answers -------------------------------------------------------------------------------

static void line_read(model *self, uint32_t line) {
    const bk_reader reader = bk_document_reader(self->document);
    line_now.start = bk_line_start(&reader, (bk_line){line}).of[BK_SUM_BYTES];
    line_now.end = bk_line_end(&reader, (bk_line){line}).of[BK_SUM_BYTES];
    line_now.count = 0;
    line_now.hints_count = 0;
    const bk_hint_place *places = NULL;
    const bk_mark_range range = {.start = line_now.start, .end = line_now.end};
    const uint32_t places_count = bk_hints_find(&self->projection.hints, range, &places);
    uint32_t place = 0;
    for (uint32_t at = line_now.start; at <= line_now.end; at += 1) {
        for (; place < places_count && places[place].at == at; place += 1) {
            const uint32_t index = places[place].index;
            const bk_hint_entry *entry = bk_hints_entry(&self->projection.hints, index);
            line_now.hints[line_now.hints_count] = (model_hint){.at = line_now.count,
                .bytes = entry->bytes,
                .width = entry->width,
                .look = self->projection.hints.marks.nodes[index].value};
            line_now.hints_count += 1;
            for (uint32_t byte = 0; byte < entry->bytes; byte += 1) {
                TEST_CHECK(line_now.count < MODEL_JOINED_MAX);
                line_now.text[line_now.count] = bk_hints_text(&self->projection.hints, index)[byte];
                line_now.from[line_now.count] = UINT32_MAX;
                line_now.count += 1;
            }
        }
        if (at == line_now.end) break;
        TEST_CHECK(line_now.count < MODEL_JOINED_MAX);
        TEST_CHECK(bk_reader_copy(&reader, (bk_byte){at}, &line_now.text[line_now.count], 1) == 1);
        line_now.from[line_now.count] = at;
        line_now.count += 1;
    }
    TEST_CHECK(place == places_count);
}

static void tokens_read(model *self, uint32_t line) {
    const bk_token *first = NULL;
    uint32_t steps = UINT32_MAX;
    TEST_CHECK(bk_colours_line(&self->slow, line, &steps, &first, &tokens_of_line_count));
    TEST_CHECK(tokens_of_line_count <= MODEL_TEXT_MAX);
    memcpy(tokens_of_line, first, tokens_of_line_count * sizeof(bk_token));
}

static const bk_token *token_of(uint32_t column) {
    uint32_t index = 0;
    while (index + 1U < tokens_of_line_count && tokens_of_line[index + 1U].start <= column) {
        index += 1;
    }
    return &tokens_of_line[index];
}

static bool type_is_same(const model *self, uint32_t type, uint32_t slow) {
    if (type == BK_INDEX_NONE || slow == BK_INDEX_NONE) return type == slow;
    const bk_name left = bk_lexer_name(&self->colours.lexer, type);
    const bk_name right = bk_lexer_name(&self->slow.lexer, slow);
    return left.size == right.size && memcmp(left.text, right.text, left.size) == 0;
}

// Where a byte of the line is with its hints: after the ones that are there, or before them.
static uint32_t joined_after(uint32_t byte) {
    uint32_t at = 0;
    while (at < line_now.count && line_now.from[at] != byte) at += 1;
    return at;
}

static uint32_t joined_before(uint32_t byte) {
    return byte == line_now.start ? 0 : joined_after(byte - 1U) + 1U;
}

// The checks of one row --------------------------------------------------------------------------

static bool piece_has_look(const bk_frame *frame, const bk_row_piece *piece, uint32_t look) {
    for (uint32_t index = 0; index < piece->looks_count; index += 1) {
        if (frame->pieces.looks[piece->looks + index] == look) return true;
    }
    return false;
}

static bool is_in_selection(const model *self, uint32_t line, uint32_t column) {
    const bk_spot spot = {.line = {line}, .column = column};
    for (uint32_t index = 0; index < self->selections_count; index += 1) {
        const bk_spot first = bk_selection_first(&self->selections[index]);
        const bk_spot last = bk_selection_last(&self->selections[index]);
        if (bk_spot_compare(first, spot) <= 0 && bk_spot_compare(spot, last) < 0) return true;
    }
    return false;
}

static void row_hints_check(
    const bk_frame *frame, const bk_frame_row *row, const bk_view_row *view) {
    const uint32_t end = view->joined + row->bytes;
    for (uint32_t index = 0; index < line_now.hints_count; index += 1) {
        const model_hint *hint = &line_now.hints[index];
        bool is_found = false;
        for (uint32_t each = 0; each < row->pieces_count; each += 1) {
            const bk_row_piece *piece = &frame->pieces.items[row->pieces + each];
            const uint32_t at = view->joined + piece->range.start;
            const bool has_look = piece_has_look(frame, piece, hint->look);
            const bool is_width = (piece->flags & BK_PIECE_WIDTH) != 0;
            if (hint->bytes == 0) {
                if (!has_look) continue;
                TEST_CHECK(is_width && at == hint->at);
                is_found = true;
            } else if (piece->range.start < piece->range.end) {
                TEST_CHECK(has_look == (at >= hint->at && at < hint->at + hint->bytes));
            }
        }
        if (hint->bytes > 0) continue;
        const bool has_end = view->is_last && row->bytes == view->bytes;
        const bool is_before = hint->at < end || (hint->at == end && has_end);
        TEST_CHECK(is_found == (hint->at >= view->joined && is_before));
    }
}

// Where all of it ends, letter by letter, unless a hint has a width of its own.
static void row_width_check(
    const model *self, const bk_frame *frame, const bk_frame_row *row, const bk_view_row *view) {
    if ((row->flags & BK_FRAME_ROW_IS_ORDERED) != 0) return;
    for (uint32_t index = 0; index < line_now.hints_count; index += 1) {
        if (line_now.hints[index].width > 0) return;
    }
    bool is_rough = false;
    const uint64_t end = bk_line_text_width(&self->projection.rules, &frame->text[row->text],
        row->bytes, view->width_before, &is_rough);
    TEST_CHECK(!is_rough);
    TEST_CHECK(row->width == view->start_width + end);
}

static bk_row_order_rules order_rules_of(model *self) {
    return (bk_row_order_rules){.decorations = &self->decorations,
        .filter = self->options.filter,
        .colours = self->is_plain ? NULL : &self->colours,
        .given = {self->has_given[0] ? &self->given[0] : NULL,
            self->has_given[1] ? &self->given[1] : NULL},
        .direction = self->direction,
        .row_bytes_max = self->options.row_bytes_max,
        .width = (uint64_t)self->screen.width,
        .is_control_shown = self->options.is_control_shown};
}

// Where the row is, asked again from nothing.
static void row_order_check(model *self, const bk_frame_row *row, const bk_frame_memory *memory) {
    const bool is_ordered = (row->flags & BK_FRAME_ROW_IS_ORDERED) != 0;
    TEST_CHECK(is_ordered == (memory->order != 0));
    if (!self->has_order) {
        TEST_CHECK(!is_ordered);
        return;
    }
    // With few steps, the colours of now may be better than the ones that it had.
    if (self->options.colour_lines != UINT32_MAX) return;
    const bk_row_order_rules rules = order_rules_of(self);
    bk_row_order_start(&self->slow_order, &self->projection, &rules);
    const bk_view_row view = bk_projection_row(&self->projection, row->row);
    bool is_rough = false;
    TEST_CHECK(bk_row_order_open(&self->slow_order, &view, &is_rough) == is_ordered);
    TEST_CHECK(!is_rough);
    const bool is_from_right = (row->flags & BK_FRAME_ROW_FROM_RIGHT) != 0;
    if (!is_ordered) {
        TEST_CHECK(!is_from_right);
        return;
    }
    TEST_CHECK(bk_row_order_is_from_right(&self->slow_order) == is_from_right);
    TEST_CHECK(row->start_width == self->slow_order.left);
    TEST_CHECK(row->width == self->slow_order.right);
    TEST_CHECK(memory->order == bk_row_order_number(&self->slow_order));
    model_counts_add(self->counts, "compared: rows in two directions", 1);
}

static uint64_t row_extent(const bk_frame_row *row) {
    const bool is_from_right = (row->flags & BK_FRAME_ROW_FROM_RIGHT) != 0;
    return is_from_right ? row->width - row->start_width : row->width;
}

// What the layers say of a byte of the text. A letter is not cut: it has what its first byte has.
static bool given_is_right(const model *self, const bk_row_piece *piece, uint32_t byte) {
    while (byte != UINT32_MAX && (line_now.text[joined_after(byte)] & 0xC0U) == 0x80U) {
        byte -= 1;
    }
    for (uint32_t layer = 0; layer < BK_GIVEN_LAYERS; layer += 1) {
        uint32_t expected = BK_GIVEN_NONE;
        if (self->has_given[layer] && byte != UINT32_MAX) {
            const bk_given *given = &self->given[layer];
            bk_given_walk walk = bk_given_search(
                given, (bk_mark_range){.start = byte, .end = byte + 1U});
            bk_given_token token;
            if (bk_given_next(given, &walk, &token)) expected = token.value;
        }
        if (piece->given[layer] != expected) return false;
        if (expected != BK_GIVEN_NONE) {
            model_counts_add(self->counts, "compared: letters with a given token", 1);
        }
    }
    return true;
}

static void row_letters_check(
    const model *self, const bk_frame *frame, const bk_frame_row *row, const bk_view_row *view) {
    TEST_CHECK(row->bytes <= view->bytes);
    TEST_CHECK(row->bytes <= self->options.row_bytes_max);
    const bool is_cut = row->bytes < view->bytes;
    TEST_CHECK(is_cut == ((row->flags & BK_FRAME_ROW_IS_CUT) != 0));
    // Only a letter that does not fit makes it shorter than it could be.
    if (is_cut) TEST_CHECK(row->bytes + 4U > self->options.row_bytes_max);
    TEST_CHECK(memcmp(&frame->text[row->text], &line_now.text[view->joined], row->bytes) == 0);
    TEST_CHECK(view->is_last == ((row->flags & BK_FRAME_ROW_IS_LAST) != 0));
    if ((row->flags & BK_FRAME_ROW_IS_ORDERED) == 0) {
        TEST_CHECK(row->start_width == view->start_width);
    }
    TEST_CHECK(row->width_before == view->width_before);

    const bool is_late = (row->flags & BK_FRAME_ROW_IS_LATE) != 0;
    if (self->options.colour_lines == UINT32_MAX) TEST_CHECK(!is_late);
    // When nobody knows the state of the line, it may have the colours of the one that it had.
    const bool is_known = self->is_plain || view->line < self->colours.known;
    if (is_late) TEST_CHECK(!is_known);
    if (!is_known) TEST_CHECK(frame->is_late);
    uint32_t at = 0;
    for (uint32_t index = 0; index < row->pieces_count; index += 1) {
        const bk_row_piece *piece = &frame->pieces.items[row->pieces + index];
        TEST_CHECK(piece->range.start == at);
        for (; at < piece->range.end; at += 1) {
            const uint32_t from = line_now.from[view->joined + at];
            const bool is_blank = (piece->flags & BK_PIECE_BLANKS) != 0;
            TEST_CHECK(given_is_right(self, piece, is_blank ? UINT32_MAX : from));
            if (from == UINT32_MAX || is_late || is_blank) {
                TEST_CHECK(piece->token == BK_INDEX_NONE);
            } else if (is_known) {
                const bk_token *token = token_of(from - line_now.start);
                TEST_CHECK(self->is_plain || type_is_same(self, piece->token, token->type));
                if (self->is_plain) TEST_CHECK(piece->token == BK_INDEX_NONE);
            }
        }
    }
    TEST_CHECK(at == row->bytes);
    if (self->options.blanks != BK_BLANKS_SELECTED) return;
    for (uint32_t index = 0; index < row->pieces_count; index += 1) {
        const bk_row_piece *piece = &frame->pieces.items[row->pieces + index];
        for (at = piece->range.start; at < piece->range.end; at += 1) {
            const uint32_t from = line_now.from[view->joined + at];
            if (from == UINT32_MAX || frame->text[row->text + at] != ' ') continue;
            const bool is_blank = (piece->flags & BK_PIECE_BLANKS) != 0;
            TEST_CHECK(is_blank == is_in_selection(self, view->line, from - line_now.start));
        }
    }
}

static bk_bracket_mark brackets_now[MODEL_TEXT_MAX];
static uint32_t brackets_now_count;

static void brackets_read(model *self) {
    bk_bracket_found_marks found = {.marks = brackets_now, .max = MODEL_TEXT_MAX};
    const bk_bracket_range all = {.start = 0, .end = self->bytes};
    bk_bracket_find_marks(&self->pairs, all, true, &found);
    TEST_CHECK(!found.has_more);
    brackets_now_count = self->has_brackets ? found.count : 0;
}

// The look that the bracket at a byte of the text gives it, or `UINT32_MAX`.
static uint32_t bracket_look(const model *self, uint32_t byte) {
    for (uint32_t index = 0; index < brackets_now_count; index += 1) {
        const bk_bracket_mark *mark = &brackets_now[index];
        if (byte < mark->at.start || byte >= mark->at.end) continue;
        if (mark->is_unexpected) return BRACKET_LOOK_UNEXPECTED;
        const uint32_t level = self->brackets.by_kind ? mark->level_same : (uint32_t)mark->level;
        return BRACKET_LOOK + (level % self->brackets.looks_count);
    }
    return UINT32_MAX;
}

static void row_brackets_check(
    const model *self, const bk_frame *frame, const bk_frame_row *row, const bk_view_row *view) {
    uint32_t count = 0;
    for (uint32_t index = 0; index < row->pieces_count; index += 1) {
        const bk_row_piece *piece = &frame->pieces.items[row->pieces + index];
        for (uint32_t at = piece->range.start; at < piece->range.end; at += 1) {
            const uint32_t from = line_now.from[view->joined + at];
            const uint32_t look = from == UINT32_MAX ? from : bracket_look(self, from);
            if (look != UINT32_MAX) count += 1;
            TEST_CHECK(piece_has_look(frame, piece, BRACKET_LOOK_UNEXPECTED) ==
                       (look == BRACKET_LOOK_UNEXPECTED));
            for (uint32_t each = 0; each < 8U; each += 1) {
                const uint32_t one = BRACKET_LOOK + each;
                TEST_CHECK(piece_has_look(frame, piece, one) == (look == one));
            }
        }
    }
    model_counts_add(self->counts, "compared: brackets with their look", count);
}

// Whether a decoration has all of its letters over one kind of code.
static bool code_is(bk_mark_range range, uint32_t kind) {
    if (range.start < line_now.start) range.start = line_now.start;
    if (range.end > line_now.end) range.end = line_now.end;
    TEST_CHECK(range.start <= range.end);
    for (uint32_t at = range.start; at <= range.end; at += 1) {
        if (token_of(at - line_now.start)->kind != kind) return false;
    }
    return true;
}

// The part of a range that is in a row, letter by letter, and whether it starts or ends there.
static void row_part_check(const model *self, const bk_view_row *view, bk_mark_range range,
    const bk_row_decoration *found) {
    const uint32_t end = view->joined + view->bytes;
    const bool is_empty = range.start == range.end;
    const bool has_start = range.start >= line_now.start && range.start <= line_now.end;
    const bool has_end = range.end >= line_now.start && range.end <= line_now.end;
    if (range.start > line_now.end || range.end < line_now.start) {
        TEST_CHECK(found == NULL);
        return;
    }
    const uint32_t from = has_start ? joined_after(range.start) : 0;
    uint32_t to = has_end ? joined_before(range.end) : line_now.count;
    if (is_empty) to = from;
    // Something without letters is where its start is.
    const bool is_after = from > end || (from == end && !view->is_last);
    // What goes on after the line has its last row too, also if there are no letters in it: only a
    // hint that is as wide as the app says.
    const bool is_over = has_end && to == view->joined && view->row_in_line > 0;
    const bool is_before = to < view->joined || is_over;
    const bool is_here = is_empty ? !is_after && from >= view->joined : !is_after && !is_before;
    TEST_CHECK((found != NULL) == is_here);
    if (!is_here) return;
    TEST_CHECK(found->range.start == (from > view->joined ? from - view->joined : 0));
    TEST_CHECK(found->range.end == (to < end ? to : end) - view->joined);
    TEST_CHECK(((found->row_flags & BK_ROW_STARTS) != 0) == (has_start && from >= view->joined));
    // What ends in hidden lines ends with the line that is seen before them.
    bool ends_here = has_end && to <= end;
    if (!has_end && view->is_last) {
        const bk_reader reader = bk_document_reader(self->document);
        const uint32_t last = bk_reader_place(&reader, (bk_byte){range.end}).of[BK_SUM_BREAKS];
        ends_here = last > view->line;
        for (uint32_t line = view->line + 1U; line <= last; line += 1) {
            if (bk_projection_is_seen(&self->projection, (bk_line){line})) ends_here = false;
        }
    }
    TEST_CHECK(((found->row_flags & BK_ROW_ENDS) != 0) == ends_here);
}

static void row_decoration_check(const model *self, const bk_frame *frame, const bk_frame_row *row,
    const bk_view_row *view, bk_mark mark) {
    const bk_decoration decoration = bk_decorations_get(&self->decorations, mark);
    const bk_mark_range range = bk_marks_range(&self->decorations.marks, mark);
    const bk_row_decoration *found = NULL;
    for (uint32_t index = 0; index < row->decorations_count; index += 1) {
        const bk_row_decoration *each = &frame->decorations[row->decorations + index];
        if (each->decoration.look != decoration.look) continue;
        TEST_CHECK(found == NULL);
        found = each;
    }
    const bool is_in_line = range.start <= line_now.end && range.end >= line_now.start;
    TEST_CHECK(found == NULL || found->range.end <= row->bytes);
    if ((decoration.flags & BK_DECORATION_WHOLE_LINE) != 0) {
        TEST_CHECK((found != NULL) == is_in_line);
        if (found == NULL) return;
        TEST_CHECK(found->range.start == 0 && found->range.end == view->bytes);
        return;
    }
    row_part_check(self, view, range, found);
    if (found != NULL) TEST_CHECK(is_in_line && found->range.end <= view->bytes);
    const bool is_text = (decoration.paint & BK_PAINT_TEXT) != 0;
    uint32_t piece = row->pieces;
    for (uint32_t at = 0; at < view->bytes; at += 1) {
        const uint32_t from = line_now.from[view->joined + at];
        if (from == UINT32_MAX) continue;
        const bool is_over = from >= range.start && from < range.end;
        const bool is_found = found != NULL && at >= found->range.start && at < found->range.end;
        TEST_CHECK(is_over == is_found);
        if (at >= row->bytes || !is_text) continue;
        while (frame->pieces.items[piece].range.end <= at) piece += 1;
        const bool is_hidden = found != NULL && (found->row_flags & BK_ROW_IS_HIDDEN) != 0;
        const bool is_painted = piece_has_look(frame, &frame->pieces.items[piece], decoration.look);
        TEST_CHECK(is_painted == (is_over && !is_hidden));
    }
    if (found == NULL) return;
    const bool is_known = self->options.colour_lines == UINT32_MAX && !self->is_plain;
    const uint32_t kind = (decoration.flags & BK_DECORATION_HIDE_IN_COMMENT) != 0 ? BK_CODE_COMMENT
                                                                                  : BK_CODE_STRING;
    const uint32_t hides = BK_DECORATION_HIDE_IN_COMMENT | BK_DECORATION_HIDE_IN_STRING;
    // In one row, the part of it is all of it.
    const bool is_one = view->row_in_line == 0 && view->is_last;
    if (is_known && is_one && (decoration.flags & hides) != 0 &&
        (decoration.flags & hides) != hides) {
        const bool is_hidden = (found->row_flags & BK_ROW_IS_HIDDEN) != 0;
        TEST_CHECK(is_hidden == code_is(range, kind));
    }
}

static bool rows_are_same(
    const bk_frame *left, const bk_frame_row *a, const bk_frame *right, const bk_frame_row *b) {
    if (a->bytes != b->bytes || a->flags != b->flags || a->height != b->height) return false;
    if (a->start_width != b->start_width || a->width_before != b->width_before) return false;
    if (a->width != b->width) return false;
    if (a->pieces_count != b->pieces_count) return false;
    if (a->decorations_count != b->decorations_count) return false;
    if (memcmp(&left->text[a->text], &right->text[b->text], a->bytes) != 0) return false;
    for (uint32_t index = 0; index < a->pieces_count; index += 1) {
        const bk_row_piece *one = &left->pieces.items[a->pieces + index];
        const bk_row_piece *two = &right->pieces.items[b->pieces + index];
        if (one->range.end != two->range.end || one->token != two->token) return false;
        if (one->flags != two->flags || one->looks_count != two->looks_count) return false;
        if (memcmp(one->given, two->given, sizeof(one->given)) != 0) return false;
        const uint32_t *looks_one = &left->pieces.looks[one->looks];
        const uint32_t *looks_two = &right->pieces.looks[two->looks];
        if (memcmp(looks_one, looks_two, one->looks_count * sizeof(uint32_t)) != 0) return false;
    }
    for (uint32_t index = 0; index < a->decorations_count; index += 1) {
        const bk_row_decoration *one = &left->decorations[a->decorations + index];
        const bk_row_decoration *two = &right->decorations[b->decorations + index];
        if (one->range.start != two->range.start || one->range.end != two->range.end) return false;
        if (one->row_flags != two->row_flags) return false;
        if (one->decoration.look != two->decoration.look) return false;
        if (one->decoration.order != two->decoration.order) return false;
        if (one->decoration.owner != two->decoration.owner) return false;
        if (one->decoration.paint != two->decoration.paint) return false;
        if (one->decoration.flags != two->decoration.flags) return false;
        if (one->decoration.lane != two->decoration.lane) return false;
    }
    return true;
}

// The checks of a frame --------------------------------------------------------------------------

typedef struct model_cursor {
    bk_view_place at;
    bk_view_row view;
} model_cursor;

static model_cursor cursor_find(model *self, uint32_t selection) {
    const bk_reader reader = bk_document_reader(self->document);
    const bk_spot place = self->selections[selection].place;
    const uint32_t start = bk_line_start(&reader, place.line).of[BK_SUM_BYTES];
    const bk_byte byte = {start + place.column};
    const uint32_t aside = self->asides[selection];
    model_cursor found;
    do {
        found.at = aside > 0 ? bk_projection_place_aside(&self->projection, byte, aside)
                             : bk_projection_place_of(&self->projection, byte, self->affinity);
        found.view = bk_projection_row(&self->projection, found.at.row);
    } while (model_fonts_give(&self->projection, self->fonts));
    return found;
}

// A cursor is once on the screen if its row is, and the byte of its row is its place. It may
// measure lines above the screen, and then its rows have other numbers.
static bool cursor_is_right(
    const model *self, const bk_frame *frame, uint32_t selection, const model_cursor *now) {
    uint32_t row = 0;
    for (; row < frame->rows_count; row += 1) {
        const bk_frame_row *each = &frame->rows[row];
        if (each->line == now->view.line && each->row_in_line == now->view.row_in_line) break;
    }
    const bool is_here = row < frame->rows_count && bk_projection_is_seen(&self->projection,
                                                        self->selections[selection].place.line);
    uint32_t found = 0;
    for (uint32_t cursor = 0; cursor < frame->cursors_count; cursor += 1) {
        const bk_frame_cursor *each = &frame->cursors[cursor];
        if (each->selection != selection) continue;
        found += 1;
        if (each->row != row || each->at != now->at.at) return false;
    }
    // After the cut there is nothing.
    const bool is_cut = is_here && now->at.at > frame->rows[row].bytes;
    return found == (is_here && !is_cut ? 1U : 0U);
}

// False if looking for some cursor counted rows of a long line that were a guess, and it is not
// where the frame has it, which is made with the ones from before.
static bool cursors_check(model *self, const bk_frame *frame) {
    const uint64_t moves = self->projection.moves;
    for (uint32_t index = 0; index < self->selections_count; index += 1) {
        const model_cursor now = cursor_find(self, index);
        if (cursor_is_right(self, frame, index, &now)) continue;
        TEST_CHECK(self->has_guesses && self->projection.moves != moves);
        return false;
    }
    return true;
}

static void row_selections_check(
    const model *self, const bk_frame *frame, uint32_t row, const bk_view_row *view) {
    for (uint32_t index = 0; index < self->selections_count; index += 1) {
        const bk_spot first = bk_selection_first(&self->selections[index]);
        const bk_spot last = bk_selection_last(&self->selections[index]);
        const bk_frame_selection *found = NULL;
        for (uint32_t each = 0; each < frame->selections_count; each += 1) {
            if (frame->selections[each].row != row) continue;
            if (frame->selections[each].selection != index) continue;
            TEST_CHECK(found == NULL);
            found = &frame->selections[each];
            TEST_CHECK(found->range.end <= frame->rows[row].bytes);
        }
        for (uint32_t at = 0; at < view->bytes; at += 1) {
            const uint32_t from = line_now.from[view->joined + at];
            if (from == UINT32_MAX) continue;
            const bk_spot spot = {.line = {view->line}, .column = from - line_now.start};
            const bool is_over = bk_spot_compare(first, spot) <= 0 &&
                                 bk_spot_compare(spot, last) < 0;
            const bool is_found = found != NULL && at >= found->range.start &&
                                  at < found->range.end;
            TEST_CHECK(is_over == is_found);
        }
    }
}

// While there are lines that nobody measured, asking for a row outside of the screen may move the
// others, so then only the ones on the screen are checked.
static void screen_check(model *self, const bk_frame *frame, bool is_measured) {
    const uint64_t bottom = frame->window.top + self->screen.height;
    const uint32_t rows = bk_projection_rows(&self->projection);
    // The frame says which lines are the last to be joined.
    const bk_spans *spans = &self->projection.spans;
    for (uint32_t index = 0; is_measured && index < frame->rows_count; index += 1) {
        TEST_CHECK(frame->rows[index].line - spans->keep_line < spans->keep_lines);
    }
    for (uint32_t index = 0; index < frame->rows_count; index += 1) {
        const bk_frame_row *row = &frame->rows[index];
        if (index > 0) TEST_CHECK(row->row == row[-1].row + 1U);
        const bk_box box = bk_vertical_row(&self->projection, row->row);
        TEST_CHECK(box.top + self->screen.space_top == row->top);
        TEST_CHECK(box.height == row->height);
    }
    if (!is_measured) return;
    if (frame->rows_count > 0) {
        const bk_frame_row *first = frame->rows;
        const bk_frame_row *last = &frame->rows[frame->rows_count - 1U];
        TEST_CHECK(first->row <= frame->window.first || frame->zones_count > 0);
        if (first->row > 0) {
            const bk_box box = bk_vertical_row(&self->projection, first->row - 1U);
            TEST_CHECK(box.top + box.height + self->screen.space_top <= frame->window.top);
        }
        if (last->row + 1U < rows) {
            const bk_box box = bk_vertical_row(&self->projection, last->row + 1U);
            TEST_CHECK(box.top + self->screen.space_top >= bottom);
        }
    }
    for (uint32_t index = 0; index < self->zones_count; index += 1) {
        const bk_box box = zone_place(&self->projection, self->zones[index]);
        const uint64_t top = box.top + self->screen.space_top;
        const bool is_here = box.height > 0 && top < bottom && top + box.height > frame->window.top;
        uint32_t found = 0;
        for (uint32_t each = 0; each < frame->zones_count; each += 1) {
            if (frame->zones[each].zone.index != self->zones[index].index) continue;
            TEST_CHECK(frame->zones[each].zone.age == self->zones[index].age);
            TEST_CHECK(frame->zones[each].look ==
                       bk_marks_value(&self->projection.heights.zones, self->zones[index]));
            found += 1;
            TEST_CHECK(frame->zones[each].top == top);
            TEST_CHECK(frame->zones[each].height == box.height);
        }
        TEST_CHECK(found == (is_here ? 1U : 0U));
    }
}

// The two frames that `frames` has: the last one and the one before, which nobody has changed yet.
static void stamps_check(const model *self, const bk_frame *frame) {
    const bk_frame *before = &self->frames.frames[1U - self->frames.current];
    TEST_CHECK(before != frame);
    const bk_frame_memory *now = self->frames.memory[self->frames.current];
    const bk_frame_memory *last = self->frames.memory[1U - self->frames.current];
    uint64_t kept = 0;
    for (uint32_t index = 0; index < frame->rows_count; index += 1) {
        const bk_frame_row *row = &frame->rows[index];
        if (index > 0) TEST_CHECK(row->stamp != row[-1].stamp);
        for (uint32_t old = 0; old < before->rows_count; old += 1) {
            if (before->rows[old].stamp != row->stamp) continue;
            TEST_CHECK(rows_are_same(frame, row, before, &before->rows[old]));
            TEST_CHECK(now[index].order == last[old].order);
            const uint64_t place = self->places[self->frames.current][index];
            const uint64_t place_before = self->places[1U - self->frames.current][old];
            TEST_CHECK(place == 0 || place_before == 0 || place == place_before);
            kept += 1;
        }
    }
    model_counts_add(self->counts, "compared: rows with their stamp of the frame before", kept);
}

static uint64_t bytes_mix(uint64_t mix, const void *memory, uint64_t bytes) {
    const uint8_t *from = memory;
    for (uint64_t at = 0; at < bytes; at += 1) mix = (mix ^ from[at]) * 0x100000001B3ULL;
    return mix;
}

// A number that changes if the frame does.
static uint64_t frame_mix(const bk_frame *frame) {
    uint64_t mix = 0xCBF29CE484222325ULL;
    mix = bytes_mix(mix, frame->text, frame->text_bytes);
    for (uint32_t index = 0; index < frame->rows_count; index += 1) {
        mix = bytes_mix(mix, &frame->rows[index].stamp, sizeof(uint64_t));
        mix = bytes_mix(mix, &frame->rows[index].line, sizeof(uint32_t));
    }
    for (uint32_t index = 0; index < frame->pieces.items_count; index += 1) {
        mix = bytes_mix(mix, &frame->pieces.items[index].range, sizeof(bk_row_range));
    }
    for (uint32_t index = 0; index < frame->decorations_count; index += 1) {
        mix = bytes_mix(mix, &frame->decorations[index].range, sizeof(bk_row_range));
    }
    return mix;
}

// The same frame made from nothing. False if some rows of a long line that were a guess were
// counted meanwhile: then the two frames may be cut at other places.
static bool again_check(model *self, const bk_frame *frame, const bk_frame_source *from) {
    // With few steps, the second one has better colours.
    if (self->options.colour_lines != UINT32_MAX) return true;
    const uint64_t epoch = self->colours.epoch;
    const uint64_t version = bk_projection_seen_version(&self->projection);
    self->again.is_stale = true;
    const bk_frame *again = bk_frames_next(&self->again, from);
    TEST_CHECK(again != NULL || self->has_guesses);
    if (bk_projection_seen_version(&self->projection) != version || again == NULL) {
        TEST_CHECK(self->has_guesses);
        return false;
    }
    // There is so much room that the types have the same numbers.
    TEST_CHECK(self->colours.epoch == epoch);
    TEST_CHECK(again->left_out == 0 && again->is_late == frame->is_late);
    TEST_CHECK(again->window.top == frame->window.top);
    TEST_CHECK(again->widest == frame->widest);
    TEST_CHECK(again->rows_count == frame->rows_count);
    TEST_CHECK(again->zones_count == frame->zones_count);
    TEST_CHECK(again->selections_count == frame->selections_count);
    TEST_CHECK(again->cursors_count == frame->cursors_count);
    for (uint32_t index = 0; index < frame->rows_count; index += 1) {
        const bk_frame_row *one = &frame->rows[index];
        const bk_frame_row *other = &again->rows[index];
        TEST_CHECK(one->row == other->row && one->top == other->top);
        TEST_CHECK(one->line == other->line && one->row_in_line == other->row_in_line);
        TEST_CHECK(rows_are_same(frame, one, again, other));
    }
    model_counts_rebuilt(self->counts);
    model_counts_add(self->counts, "compared: rows made from nothing", frame->rows_count);
    return true;
}

// Where the letters of each row are, as the app would ask it now. It paints them again only for
// another stamp.
static void places_keep(model *self, const bk_frame *frame) {
    static bk_row_letter letters[MODEL_JOINED_MAX];
    uint64_t *places = self->places[self->frames.current];
    const bk_frame_memory *memory = self->frames.memory[self->frames.current];
    TEST_CHECK(frame->rows_count <= MODEL_ROWS_MAX);
    for (uint32_t index = 0; index < frame->rows_count; index += 1) {
        const bk_frame_row *row = &frame->rows[index];
        places[index] = 0;
        const bk_view_row view = bk_projection_row(&self->projection, row->row);
        // It was a guess, and other rows are there now.
        if (view.line != row->line || view.row_in_line != row->row_in_line) continue;
        if (view.joined != memory[index].joined || view.bytes < row->bytes) continue;
        if (view.width_before != row->width_before) continue;
        const bk_row_letters own = {.projection = &self->projection,
            .row = &view,
            .text = &frame->text[row->text],
            .bytes = row->bytes};
        bool is_rough = false;
        const uint32_t count = bk_row_letters_copy(&own, 0, letters, MODEL_JOINED_MAX, &is_rough);
        TEST_CHECK(!is_rough && count <= MODEL_JOINED_MAX);
        places[index] = bytes_mix(14695981039346656037ULL, letters, count * sizeof(letters[0])) |
                        1U;
    }
}

// The next frame. The app gives the widths that are missing, and until then it has the last one.
static const bk_frame *frame_next(model *self, const bk_frame_source *from) {
    const bk_frame *last = &self->frames.frames[self->frames.current];
    const uint64_t mix = frame_mix(last);
    const bk_frame *frame = bk_frames_next(&self->frames, from);
    while (frame == NULL) {
        TEST_CHECK(last == &self->frames.frames[self->frames.current]);
        TEST_CHECK(frame_mix(last) == mix);
        TEST_CHECK(model_fonts_give(&self->projection, self->fonts));
        frame = bk_frames_next(&self->frames, from);
        model_counts_add(self->counts, "compared: frames that waited for widths", 1);
    }
    TEST_CHECK(frame->left_out == 0);
    places_keep(self, frame);
    return frame;
}

// How many lines that may have guesses somebody looks at for a frame.
static uint32_t long_lines_seen(model *self, const bk_frame *frame) {
    uint32_t count = 0;
    for (uint32_t line = 0; line < self->lines; line += 1) {
        bool is_seen = false;
        for (uint32_t index = 0; index < frame->rows_count && !is_seen; index += 1) {
            is_seen = frame->rows[index].line == line;
        }
        for (uint32_t index = 0; index < self->selections_count && !is_seen; index += 1) {
            is_seen = self->selections[index].place.line.at == line;
        }
        if (!is_seen) continue;
        line_read(self, line);
        if (line_now.count > EXACT_BYTES) count += 1;
    }
    return count;
}

// The frame once all of its rows are counted, or NULL if they never are.
static const bk_frame *frame_settle(
    model *self, const bk_frame *frame, const bk_frame_source *from) {
    uint32_t turns = 0;
    while (!again_check(self, frame, from)) {
        // Each turn but the last one counts a part of a line.
        turns += 1;
        if (turns > MODEL_ROWS_MAX) {
            // They would never be all right, as `docs/budgets/view.md` says.
            TEST_CHECK(long_lines_seen(self, frame) >= BK_LONG_LINES);
            model_counts_add(
                self->counts, "not compared: frames with more long lines than are kept", 1);
            return NULL;
        }
        frame = frame_next(self, from);
        model_counts_add(
            self->counts, "not compared: frames before all of their rows were counted", 1);
    }
    return frame;
}

// The next frame, against everything. False if it has to be done again for the cursors.
static bool frame_check(model *self, bool is_measured) {
    static bk_view_row views[MODEL_ROWS_MAX];
    while (is_measured && bk_projection_step(&self->projection)) {
        (void)model_fonts_give(&self->projection, self->fonts);
    }
    const bk_row_order_rules rules = order_rules_of(self);
    const bk_frame_source from = {.scroll = &self->scroll,
        .decorations = &self->decorations,
        .colours = self->is_plain ? NULL : &self->colours,
        .given = {self->has_given[0] ? &self->given[0] : NULL,
            self->has_given[1] ? &self->given[1] : NULL},
        .brackets = self->has_brackets ? &self->brackets : NULL,
        .selections = self->selections,
        .selections_count = self->selections_count,
        .asides = self->asides,
        .affinity = self->affinity,
        .order = self->has_order ? &self->order : NULL,
        .order_rules = &rules};
    const bk_frame *frame = frame_next(self, &from);
    if (self->has_brackets && self->pairs.version != self->frames.brackets_version) {
        // Its colours found other brackets, and it says that the next one is needed.
        TEST_CHECK(frame->is_late);
        return false;
    }
    frame = frame_settle(self, frame, &from);
    if (frame == NULL) return true;
    stamps_check(self, frame);
    TEST_CHECK(frame->rows_count <= MODEL_ROWS_MAX);
    for (uint32_t index = 0; index < frame->rows_count; index += 1) {
        views[index] = bk_projection_row(&self->projection, frame->rows[index].row);
    }
    screen_check(self, frame, is_measured);
    bk_colours_open(&self->slow, self->document, self->language);
    brackets_read(self);
    bool is_widest_there = false;
    for (uint32_t index = 0; index < frame->rows_count; index += 1) {
        const bk_frame_row *row = &frame->rows[index];
        const bk_view_row view = views[index];
        TEST_CHECK(view.line == row->line && view.row_in_line == row->row_in_line);
        line_read(self, view.line);
        tokens_read(self, view.line);
        row_letters_check(self, frame, row, &view);
        row_brackets_check(self, frame, row, &view);
        row_width_check(self, frame, row, &view);
        row_order_check(self, row, &self->frames.memory[self->frames.current][index]);
        TEST_CHECK(row_extent(row) <= frame->widest);
        is_widest_there = is_widest_there || row_extent(row) == frame->widest;
        const bool is_final = view.line == self->lines - 1U && line_now.start == line_now.end;
        TEST_CHECK(is_final == ((row->flags & BK_FRAME_ROW_IS_FINAL) != 0));
        row_hints_check(frame, row, &view);
        for (uint32_t each = 1; each < row->decorations_count; each += 1) {
            const bk_row_decoration *found = &frame->decorations[row->decorations + each];
            TEST_CHECK(found[-1].decoration.order <= found->decoration.order);
        }
        // What is after the cut is not there.
        bk_view_row seen = view;
        seen.bytes = row->bytes;
        seen.is_last = view.is_last && row->bytes == view.bytes;
        row_selections_check(self, frame, index, &seen);
        for (uint32_t mark = 0; mark < self->marks_count; mark += 1) {
            row_decoration_check(self, frame, row, &seen, self->marks[mark]);
        }
    }
    TEST_CHECK(is_widest_there || (frame->rows_count == 0 && frame->widest == 0));
    model_counts_add(
        self->counts, "compared: rows with the text, letter by letter", frame->rows_count);
    return cursors_check(self, frame);
}

static uint64_t model_check(model *self, bool is_measured) {
    uint32_t turns = 0;
    while (!frame_check(self, is_measured)) {
        turns += 1;
        TEST_CHECK(turns <= MODEL_ROWS_MAX);
        model_counts_add(self->counts,
            "not compared: frames before all of their rows or brackets were known", 1);
    }
    return frame_mix(&self->frames.frames[self->frames.current]);
}

// What happens -----------------------------------------------------------------------------------

static void selections_fit(model *self) {
    const bk_reader reader = bk_document_reader(self->document);
    for (uint32_t index = 0; index < self->selections_count; index += 1) {
        bk_spot *spots[] = {&self->selections[index].anchor, &self->selections[index].place};
        for (uint32_t side = 0; side < 2; side += 1) {
            bk_spot *spot = spots[side];
            if (spot->line.at >= self->lines) spot->line.at = self->lines - 1U;
            const uint32_t start = bk_line_start(&reader, spot->line).of[BK_SUM_BYTES];
            const uint32_t end = bk_line_end(&reader, spot->line).of[BK_SUM_BYTES];
            if (spot->column > end - start) spot->column = end - start;
            while (!bk_reader_is_place(&reader, start + spot->column)) spot->column -= 1;
        }
    }
}

static void text_change(model *self, source *from) {
    static const char *const words[] = {"", "a", "word and ", "\n", "one\ntwo\n\n", "\t  if (x) ",
        "\xE4\xBD\xA0\xE5\xA5\xBD", "\r\n", "/* ", " */", "// note", "'text'", "`",
        "\n    a\n    b\n", "const value = call(other, 12);\n", "\x01 \xC2\xA0  ", "{\n", "}", "([",
        ")"};
    static const char *const turned[] = {"\xD7\xA9\xD7\x9C\xD7\x95\xD7\x9D ", "\xD8\xB9\xD8\xB1 12",
        "'\xD7\x90', '\xD7\x91'", "// \xD7\x90\xD7\x91\xD7\x92\n", "\xD7\x90"};
    const char *word = words[source_take(from, sizeof(words) / sizeof(words[0]))];
    if (self->has_order && source_take(from, 3) == 0) word = turned[source_take(from, 5)];
    const uint32_t start = letter_take(self, from);
    uint32_t bytes = source_take(from, 6) == 0 ? source_take(from, 300) : source_take(from, 4);
    if (bytes > self->bytes - start) bytes = self->bytes - start;
    if (self->bytes - bytes + strlen(word) > MODEL_TEXT_MAX) word = "";
    if (self->lines + 8U > MODEL_LINES_MAX) word = "";
    const bk_reader before = bk_document_reader(self->document);
    while (!bk_reader_is_place(&before, start + bytes)) bytes -= 1;
    app_edit(self->document, start, start + bytes, word);
    const bk_reader after = bk_document_reader(self->document);
    self->lines = bk_line_count(&after);
    self->bytes = bk_reader_end(&after).of[BK_SUM_BYTES];
    selections_fit(self);
}

// A command over many lines, as an indent, or an undo or a redo.
static void command_change(model *self, source *from) {
    const uint32_t kind = source_take(from, 4);
    bk_answer answer;
    bk_result result = BK_NOTHING_TO_DO;
    if (kind == 0) result = bk_document_undo(self->document, &answer);
    if (kind == 1) result = bk_document_redo(self->document, &answer);
    if (kind > 1) {
        if (self->lines + LINE_EDITS_MAX > MODEL_LINES_MAX) return;
        if (self->bytes + (LINE_EDITS_MAX * MODEL_EDIT_BYTES) > MODEL_TEXT_MAX) return;
        blk_edit edits[LINE_EDITS_MAX];
        test_random random = {.state = 1U + source_take(from, 65536)};
        const uint32_t count = line_edits(self->document, &random, edits, LINE_EDITS_MAX);
        const bk_edit_batch batch = {.edits = edits, .count = count, .forgets = true};
        result = bk_document_edit(self->document, &batch, &answer);
        TEST_CHECK(result != BK_NOTHING_TO_DO);
    }
    TEST_CHECK(result == BK_OK || result == BK_NOTHING_TO_DO || result == BK_LIMIT_REACHED);
    const bk_reader after = bk_document_reader(self->document);
    self->lines = bk_line_count(&after);
    self->bytes = bk_reader_end(&after).of[BK_SUM_BYTES];
    selections_fit(self);
}

static void hint_change(model *self, source *from) {
    static const char *const words[] = {"", ": int", "a long hint with words ", "x"};
    if (self->hints_count == MODEL_HINTS_MAX || source_take(from, 3) == 0) {
        if (self->hints_count == 0) return;
        const uint32_t index = source_take(from, self->hints_count);
        bk_projection_hint_remove(&self->projection, self->hints[index]);
        self->hints_count -= 1;
        self->hints[index] = self->hints[self->hints_count];
        return;
    }
    const char *word = words[source_take(from, 4)];
    const bk_mark_range range = range_take(self, from);
    self->looks += 1;
    const bk_hint_options options = {
        .mark = {.range = range, .value = 100000U + self->looks},
        .is_after = source_take(from, 2) == 0,
        .text = (const uint8_t *)word,
        .text_bytes = (uint32_t)strlen(word),
        .width = word[0] == 0 || source_take(from, 3) == 0 ? (1U + source_take(from, 3)) * NARROW
                                                           : 0,
    };
    bk_mark *added = &self->hints[self->hints_count];
    TEST_CHECK(bk_projection_hint_add(&self->projection, &options, added) == BK_OK);
    self->hints_count += 1;
}

static void zone_change(model *self, source *from) {
    if (self->zones_count == MODEL_ZONES_MAX || source_take(from, 2) == 0) {
        if (self->zones_count == 0) return;
        const uint32_t index = source_take(from, self->zones_count);
        bk_vertical_zone_remove(&self->projection, self->zones[index]);
        self->zones_count -= 1;
        self->zones[index] = self->zones[self->zones_count];
        return;
    }
    const bk_zone_options options = {.place = letter_take(self, from),
        .height = source_take(from, 90),
        .is_first = source_take(from, 6) == 0};
    bk_mark *added = &self->zones[self->zones_count];
    TEST_CHECK(bk_vertical_zone_add(&self->projection, &options, added) == BK_OK);
    self->zones_count += 1;
}

static void decoration_change(model *self, source *from) {
    const uint32_t action = source_take(from, 5);
    if (self->marks_count == MODEL_DECORATIONS_MAX || (action == 0 && self->marks_count > 0)) {
        const uint32_t index = source_take(from, self->marks_count);
        bk_decorations_remove(&self->decorations, self->marks[index]);
        self->marks_count -= 1;
        self->marks[index] = self->marks[self->marks_count];
        return;
    }
    self->looks += 1;
    const uint32_t paint = 1U + source_take(from, BK_PAINT_ALL);
    uint32_t flags = source_take(from, 2) == 0 ? source_take(from, 32) : 0;
    if (self->has_order) {
        const uint32_t side = source_take(from, 6);
        if (side == 0) flags |= BK_DECORATION_FROM_LEFT;
        if (side < 3) flags |= side > 0 ? BK_DECORATION_FROM_RIGHT : 0U;
    }
    const uint32_t order = source_take(from, 5);
    const bk_decoration_options options = {.range = range_take(self, from),
        .marks = source_take(from, BK_MARK_FLAGS + 1U),
        .decoration = {
            .look = self->looks, .order = (int32_t)order - 2, .paint = paint, .flags = flags}};
    if (action == 1 && self->marks_count > 0) {
        const uint32_t index = source_take(from, self->marks_count);
        bk_decorations_change(&self->decorations, self->marks[index], &options);
        return;
    }
    bk_mark *added = &self->marks[self->marks_count];
    TEST_CHECK(bk_decorations_add(&self->decorations, &options, added) == BK_OK);
    self->marks_count += 1;
}

// Only one thing of a decoration, so that what was painted is almost the same.
static void decoration_touch(model *self, source *from) {
    if (self->marks_count == 0) return;
    const bk_mark mark = self->marks[source_take(from, self->marks_count)];
    const uint32_t what = source_take(from, 3);
    bk_decoration_options options = {.range = bk_marks_range(&self->decorations.marks, mark),
        .decoration = bk_decorations_get(&self->decorations, mark)};
    self->looks += 1;
    if (what == 0) options.decoration.look = self->looks;
    if (what == 1) options.decoration.order += 1;
    if (what == 2) options.decoration.paint ^= BK_PAINT_TEXT | BK_PAINT_BACK;
    if (options.decoration.paint == 0) options.decoration.paint = BK_PAINT_BACK;
    bk_decorations_change(&self->decorations, mark, &options);
}

static void tall_change(model *self, source *from) {
    if (self->tall_count == MODEL_TALL_MAX) {
        self->tall_count -= 1;
        bk_vertical_tall_remove(&self->projection, self->tall[self->tall_count]);
        return;
    }
    const uint32_t parts = (8U + source_take(from, 40)) * (BK_ROW_PARTS / 16U);
    bk_mark *added = &self->tall[self->tall_count];
    const bk_mark_range range = range_take(self, from);
    TEST_CHECK(bk_vertical_tall_add(&self->projection, range, parts, added) == BK_OK);
    self->tall_count += 1;
}

static void lines_change(model *self, source *from) {
    const uint32_t line = source_take(from, self->lines);
    uint32_t count = source_take(from, 9);
    if (count > self->lines - line) count = self->lines - line;
    if (source_take(from, 2) == 0) {
        TEST_CHECK(bk_projection_show(
                       &self->projection, (bk_line){line}, count, BK_HIDDEN_BY_APP) == BK_OK);
        return;
    }
    const bk_result result = bk_projection_hide(
        &self->projection, (bk_line){line}, count, BK_HIDDEN_BY_APP);
    TEST_CHECK(result == BK_OK || result == BK_INVALID);
}

static bk_spot spot_take(const model *self, source *from) {
    const bk_reader reader = bk_document_reader(self->document);
    const uint32_t byte = letter_take(self, from);
    const uint32_t line = bk_reader_place(&reader, (bk_byte){byte}).of[BK_SUM_BREAKS];
    const uint32_t start = bk_line_start(&reader, (bk_line){line}).of[BK_SUM_BYTES];
    const uint32_t end = bk_line_end(&reader, (bk_line){line}).of[BK_SUM_BYTES];
    return (bk_spot){.line = {line}, .column = (byte < end ? byte : end) - start};
}

// Each selection ends before another one starts, as the ones of an editor, in any order.
static void selections_part(model *self, source *from) {
    bk_spot spots[2U * MODEL_SELECTIONS_MAX];
    const uint32_t count = self->selections_count;
    const uint32_t turn = source_take(from, MODEL_SELECTIONS_MAX);
    TEST_CHECK(count <= MODEL_SELECTIONS_MAX);
    for (uint32_t index = 0; index < 2U * count; index += 1) {
        const bk_selection *own = &self->selections[index / 2U];
        const bk_spot spot = index % 2U == 0 ? own->anchor : own->place;
        uint32_t at = index;
        for (; at > 0 && bk_spot_compare(spots[at - 1U], spot) > 0; at -= 1)
            spots[at] = spots[at - 1U];
        spots[at] = spot;
    }
    for (uint32_t index = 0; index < count; index += 1) {
        const uint32_t which = (index + turn) % count;
        const uint32_t back = source_take(from, 2);
        self->selections[index] = (bk_selection){
            .anchor = spots[(2U * which) + back], .place = spots[(2U * which) + 1U - back]};
    }
}

static void selections_change(model *self, source *from) {
    self->selections_count = source_take(from, MODEL_SELECTIONS_MAX + 1U);
    for (uint32_t index = 0; index < self->selections_count; index += 1) {
        const bk_spot anchor = spot_take(self, from);
        const bool is_empty = source_take(from, 3) == 0;
        self->selections[index] = (bk_selection){
            .anchor = anchor, .place = is_empty ? anchor : spot_take(self, from)};
        const bool has_aside = source_take(from, 3) == 0;
        self->asides[index] = has_aside ? source_take(from, 8) : 0;
    }
    if (source_take(from, 3) > 0) selections_part(self, from);
    if (source_take(from, 2) == 0) memset(self->asides, 0, sizeof(self->asides));
    const uint32_t affinity = source_take(from, BK_AFFINITY_RIGHT_OF_HINT + 1U);
    self->affinity = (bk_affinity)affinity;
}

// Some letters are as wide as others were.
static void widths_change(model *self, source *from) {
    const bk_widths *widths = self->rules.letter_widths;
    if (widths == NULL || widths->letters_count == 0) {
        bk_wrapping_widths *own = &self->rules.widths;
        own->wide = (1U + source_take(from, 2)) * NARROW;
        own->control = (1U + source_take(from, 2)) * NARROW;
        own->tab_size = 2U + source_take(from, 3);
        bk_projection_rules_set(&self->projection, &self->rules);
        return;
    }
    bk_letter_width letter = widths->letters[source_take(from, widths->letters_count)];
    letter.width = source_take(from, 3U * NARROW);
    TEST_CHECK(bk_projection_widths_set(&self->projection, &letter, 1) == BK_OK);
}

static void options_change(model *self, source *from) {
    const uint32_t what = source_take(from, 7);
    if (what == 6) {
        widths_change(self, from);
    } else if (self->has_order && source_take(from, 3) == 0) {
        const uint32_t direction = source_take(from, 3);
        self->direction = (bk_row_direction)direction;
        self->screen.width = 300U + source_take(from, 200);
        bk_scroll_options_set(&self->scroll, &self->screen);
    } else if (what == 5) {
        // Other fonts, or none.
        self->fonts = source_take(from, 200);
        bk_widths_clear(&self->widths);
        self->rules.letter_widths = self->fonts < 80 ? NULL : &self->widths;
        bk_projection_rules_set(&self->projection, &self->rules);
    } else if (what == 0) {
        self->rules.row_width = (uint64_t)source_take(from, 40) * NARROW;
        bk_projection_rules_set(&self->projection, &self->rules);
    } else if (what == 1) {
        self->screen.height = 40U + source_take(from, 400);
        self->screen.space_top = source_take(from, 3) == 0 ? source_take(from, 50) : 0;
        bk_scroll_options_set(&self->scroll, &self->screen);
    } else if (what == 2) {
        self->is_plain = !self->is_plain;
    } else {
        const uint32_t blanks = source_take(from, BK_BLANKS_ALL + 1U);
        self->options.blanks = (bk_blanks)blanks;
        self->options.is_control_shown = source_take(from, 2) == 0;
        self->options.row_bytes_max = source_take(from, 3) == 0 ? 5U + source_take(from, 30)
                                                                : 10000;
        self->options.colour_lines = source_take(from, 3) == 0 ? source_take(from, 4) : UINT32_MAX;
        bk_frames_options_set(&self->frames, &self->options);
        bk_frames_options_set(&self->again, &self->options);
    }
}

static void brackets_change(model *self, source *from) {
    uint32_t lines = source_take(from, 200);
    if (source_take(from, 2) == 0) {
        (void)bk_bracket_pairs_run(&self->pairs, &lines);
        return;
    }
    self->has_brackets = lines > 50U;
    self->brackets.looks_count = 1U + (lines % 6U);
    self->brackets.by_kind = lines % 2U == 0;
    self->brackets.order = (int32_t)source_take(from, 7) - 3; // Between the ones of the others.
}

// Some tokens, in a part of the text or in all of it. A layer may also come or go.
static void given_change(model *self, source *from) {
    const uint32_t layer = source_take(from, BK_GIVEN_LAYERS);
    bk_given *given = &self->given[layer];
    const uint32_t what = source_take(from, 12);
    if (what == 0) {
        bk_given_clear(given);
    } else if (what == 1) {
        self->has_given[layer] = !self->has_given[layer];
    }
    if (what <= 1) return;
    static bk_given_token tokens[MODEL_GIVEN_MAX];
    const bk_mark_range range = range_take(self, from);
    bk_given_answer answer = {.version = self->document->version, .range = range, .tokens = tokens};
    uint32_t at = range.start;
    const uint32_t step = 1U + source_take(from, 12);
    while (at < range.end && answer.count < MODEL_GIVEN_MAX) {
        const uint32_t start = at + source_take(from, step);
        const uint32_t end = start + 1U + source_take(from, step);
        self->given_values += 1;
        tokens[answer.count] = (bk_given_token){
            .start = start, .end = end, .value = self->given_values};
        answer.count += 1;
        at = end;
    }
    uint32_t left_out = 0;
    TEST_CHECK(bk_given_set(given, &answer, &left_out) == BK_OK);
}

static void action_run(model *self, source *from) {
    const uint32_t action = source_take(from, 31);
    const char *name = NULL;
    if (action == 6) {
        // The input of `frame_found.c` does not have this number.
        name = "action: a command over many lines";
        command_change(self, from);
    } else if (action < 9) {
        name = "action: other text";
        text_change(self, from);
    } else if (action < 12) {
        name = "action: another decoration";
        decoration_change(self, from);
    } else if (action < 14) {
        name = "action: other selections";
        selections_change(self, from);
    } else if (action < 16) {
        name = "action: a hint";
        hint_change(self, from);
    } else if (action == 16) {
        name = "action: lines hidden or seen again";
        lines_change(self, from);
    } else if (action == 17) {
        name = "action: a zone";
        zone_change(self, from);
    } else if (action == 18) {
        name = "action: another width, screen or option";
        options_change(self, from);
    } else if (action == 19) {
        name = "action: lines measured";
        (void)bk_projection_step(&self->projection);
    } else if (action == 20) {
        name = "action: lines coloured";
        uint32_t steps = source_take(from, 60);
        (void)bk_colours_run(&self->colours, &steps);
    } else if (action < 23) {
        name = "action: one thing of a decoration";
        decoration_touch(self, from);
    } else if (action == 23) {
        name = "action: tall rows";
        tall_change(self, from);
    } else if (action < 26) {
        name = "action: the screen goes down";
        bk_scroll_top_set(&self->scroll, bk_scroll_top(&self->scroll) + source_take(from, 90));
    } else if (action == 26) {
        name = "action: brackets read, or with other looks";
        brackets_change(self, from);
    } else if (action > 27) {
        name = "action: given tokens";
        given_change(self, from);
    } else {
        name = "action: the screen goes up";
        const uint64_t top = bk_scroll_top(&self->scroll);
        const uint32_t up = source_take(from, 300);
        bk_scroll_top_set(&self->scroll, top > up ? top - up : 0);
    }
    model_counts_add(self->counts, name, 1);
}

static void model_create(model *self) {
    const blk_grammar *grammars[] = {blk_grammar_typescript()};
    const blk_allocator allocator = app_allocator(&self->memory);
    TEST_CHECK(bk_languages_create(&allocator, grammars, 1, &self->languages) == BK_OK);
    const bk_name name = {.text = (const uint8_t *)"typescript", .size = 10};
    self->language = bk_languages_find(self->languages, name);
    TEST_CHECK(self->language != BK_INDEX_NONE);
    bk_arena arena = bk_arena_open(memory_of_model, sizeof(memory_of_model));
    const bk_projection_limits limits = {.spans_max = 900,
        .zones_max = MODEL_ZONES_MAX,
        .tall_max = MODEL_TALL_MAX,
        .hints_max = MODEL_HINTS_MAX,
        .hint_text_max = 1024,
        // Lines in parts, with all of them always right, or with guesses that go on in steps.
        .long_lines = {.parts_max = 16,
            .part_bytes = 32,
            .line_bytes = 48,
            .exact_bytes = self->has_guesses ? EXACT_BYTES : 1U << 20U,
            .step_rows = 3}};
    self->projection = bk_projection_create(&arena, &limits);
    self->scroll = bk_scroll_create(&arena);
    self->decorations = bk_decorations_create(&arena, MODEL_DECORATIONS_MAX);
    const bk_colours_limits colours = {
        .lines_max = MODEL_LINES_MAX + 1U, .tokens_max = MODEL_TEXT_MAX, .command_lines = 1000};
    self->colours = bk_colours_create(&arena, self->languages, &colours);
    self->slow = bk_colours_create(&arena, self->languages, &colours);
    self->pairs = bk_bracket_pairs_create(&arena, self->languages, MODEL_TEXT_MAX);
    const bk_frame_limits frame = {
        .pieces = {.items_max = 6000, .looks_max = 20000, .marks_max = 64},
        .rows_max = MODEL_ROWS_MAX,
        .text_max = 8192,
        .decorations_max = 64U * MODEL_DECORATIONS_MAX,
        .zones_max = MODEL_ZONES_MAX,
        .selections_max = 64U * MODEL_SELECTIONS_MAX,
        .tokens_max = 3000};
    self->frames = bk_frames_create(&arena, &frame);
    self->again = bk_frames_create(&arena, &frame);
    self->widths = bk_widths_create(&arena, MODEL_LETTERS_MAX);
    // One layer has comments of many lines, as the ones of tree-sitter.
    self->given[0] = bk_given_create(&arena, 4U * MODEL_GIVEN_MAX, true);
    self->given[1] = bk_given_create(&arena, 4U * MODEL_GIVEN_MAX, false);
    self->order = bk_row_order_create(&arena, 10000);
    self->slow_order = bk_row_order_create(&arena, 10000);
    bk_arena_seal(&arena);
}

static void model_open(model *self, bool is_wrapping, bool has_guesses) {
    *self = (model){.lines = 1,
        .has_guesses = has_guesses,
        .rules = {
            .widths = {.narrow = NARROW, .wide = 2U * NARROW, .control = NARROW, .tab_size = 4},
            .row_width = is_wrapping ? 20U * NARROW : 0}};
    TEST_CHECK(bk_wrapping_letters_set(&self->rules.letters, (const uint8_t *)"([{", 3,
                   (const uint8_t *)" \t})];,", 7) == BK_OK);
    model_create(self);
    self->document = app_document(&self->memory, "", 65536);
    TEST_CHECK(bk_projection_attach(&self->projection, self->document, &self->rules) == BK_OK);
    bk_vertical_row_height_set(&self->projection, ROW_HEIGHT);
    self->screen = (bk_scroll_options){.width = 400, .height = 210};
    bk_scroll_attach(&self->scroll, &self->projection, &self->screen);
    TEST_CHECK(bk_decorations_attach(&self->decorations, self->document) == BK_OK);
    bk_colours_open(&self->colours, self->document, self->language);
    self->tokens = (bk_tokens){.source = BK_TOKENS_COLOURS, .colours = &self->colours};
    const bk_bracket_text_of text = {.document = self->document,
        .language = self->language,
        .tokens = &self->tokens,
        .tab_size = 4};
    TEST_CHECK(bk_bracket_pairs_open(&self->pairs, &text) == BK_OK);
    for (uint32_t layer = 0; layer < BK_GIVEN_LAYERS; layer += 1) {
        TEST_CHECK(bk_given_attach(&self->given[layer], self->document) == BK_OK);
        self->has_given[layer] = true;
    }
    self->has_brackets = true;
    self->brackets = (bk_bracket_looks){.pairs = &self->pairs,
        .look_first = BRACKET_LOOK,
        .look_unexpected = BRACKET_LOOK_UNEXPECTED,
        .looks_count = 3,
        .order = 5};
    self->options = (bk_frame_options){.row_bytes_max = 10000, .colour_lines = UINT32_MAX};
    TEST_CHECK(bk_frames_attach(&self->frames, self->document, &self->options) == BK_OK);
    TEST_CHECK(bk_frames_attach(&self->again, self->document, &self->options) == BK_OK);
}

// What a click, a moved mouse or a second key ask before the frame: where a row of the last one is.
// The order that it leaves is the one of the colours of now, and the frame may have better ones.
static void order_ask(model *self, uint64_t choice) {
    const bk_frame *frame = &self->frames.frames[self->frames.current];
    if (!self->has_order || frame->rows_count == 0 || choice % 4U == 0) return;
    const uint32_t row = frame->rows[(choice / 4U) % frame->rows_count].row;
    if (row >= bk_projection_rows(&self->projection)) return;
    const bk_view_row view = bk_projection_row(&self->projection, row);
    const bk_row_order_rules rules = order_rules_of(self);
    bk_row_order_start(&self->order, &self->projection, &rules);
    bool is_rough = false;
    (void)bk_row_order_open(&self->order, &view, &is_rough);
    model_counts_add(self->counts, "action: a row asked for before its frame", 1);
}

static void model_close(model *self) {
    bk_bracket_pairs_close(&self->pairs);
    bk_frames_detach(&self->again);
    bk_frames_detach(&self->frames);
    for (uint32_t layer = 0; layer < BK_GIVEN_LAYERS; layer += 1) {
        bk_given_detach(&self->given[layer]);
    }
    bk_decorations_detach(&self->decorations, self->document);
    bk_scroll_detach(&self->scroll);
    bk_projection_detach(&self->projection);
    TEST_CHECK(bk_document_destroy(self->document) == BK_OK);
    bk_languages_destroy(self->languages);
}

static void frame_model_play(
    const uint8_t *actions, uint32_t action_bytes, bool has_order, model_counts *counts) {
    static model self;
    source from = {.bytes = actions, .count = action_bytes};
    const bool is_wrapping = source_take(&from, 3) > 0;
    model_open(&self, is_wrapping, source_take(&from, 2) == 0);
    self.counts = counts;
    self.has_order = has_order;
    uint64_t mix = model_check(&self, false);
    while (from.at < action_bytes) {
        model_counts_step(counts);
        const uint32_t count = 1U + source_take(&from, 3);
        for (uint32_t turn = 0; turn < count; turn += 1) action_run(&self, &from);
        // Whatever happened, the frame that the app has is the same.
        TEST_CHECK(frame_mix(&self.frames.frames[self.frames.current]) == mix);
        order_ask(&self, mix);
        mix = model_check(&self, source_take(&from, 2) == 0);
    }
    model_close(&self);
}

void frame_model_run(const uint8_t *actions, uint32_t action_bytes, model_counts *counts) {
    frame_model_play(actions, action_bytes, false, counts);
}

void frame_model_order_run(const uint8_t *actions, uint32_t action_bytes, model_counts *counts) {
    frame_model_play(actions, action_bytes, true, counts);
}

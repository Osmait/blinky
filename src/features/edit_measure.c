#include "features/edit_measure.h"

#include "base/assert.h"
#include "base/units.h"
#include "edit/rows.h"
#include "rules/names.h"
#include "text/blocks.h"
#include "text/document.h"
#include "text/reader.h"
#include "view/line_walk.h"
#include "view/projection.h"
#include "view/row_order.h"
#include "view/row_text.h"
#include "view/showing.h"
#include "view/vertical.h"

#include <stdbool.h>
#include <stddef.h>
#include <stdint.h>

// The letters of a row that the projection was just asked for.
static bk_row_letters measure_row(const bk_edit_measure *self, const bk_view_row *row) {
    BK_ASSERT(self->projection->line.line == row->line);
    const uint32_t bytes = bk_row_text_copy(
        self->projection, row, self->row_text, self->row_bytes_max);
    BK_ASSERT(bytes <= self->row_bytes_max);
    return (bk_row_letters){
        .projection = self->projection, .row = row, .text = self->row_text, .bytes = bytes};
}

static uint32_t measure_before(bk_edit_measure *self, const bk_row_letters *letters, uint32_t at) {
    BK_ASSERT(self->units > 0);
    BK_ASSERT(letters->bytes <= self->row_bytes_max);
    const uint32_t seen = at < letters->bytes ? at : letters->bytes;
    return bk_pixels_of(bk_row_width_before(letters, seen, &self->is_rough), self->units);
}

// The runs of a row that the projection was just asked for, or NULL if all of it goes to the right.
static const bk_row_order *measure_order(bk_edit_measure *self, const bk_view_row *row) {
    BK_ASSERT(self->projection->line.line == row->line);
    BK_ASSERT(self->axis == 0 || self->order != NULL);
    if (self->order == NULL) return NULL;
    return bk_row_order_open(self->order, row, &self->is_rough) ? self->order : NULL;
}

// A side of some letters on the screen, as it is asked for.
static uint32_t measure_side(const bk_edit_measure *self, uint32_t x) {
    BK_ASSERT(self->units > 0);
    BK_ASSERT(self->axis == 0 || self->order != NULL);
    if (self->axis == 0) return x;
    return self->axis > x ? self->axis - x : 0;
}

// Some pixels of the screen, as they are asked for.
static bk_edit_stretch measure_turn(
    const bk_edit_measure *self, uint32_t left, uint32_t right, const bk_box *box) {
    BK_ASSERT(left <= right);
    BK_ASSERT(self->axis == 0 || self->order != NULL);
    bk_edit_stretch made = {
        .top = box->top + self->space_top, .left = left, .right = right, .height = box->height};
    if (self->axis == 0) return made;
    made.left = measure_side(self, right);
    made.right = measure_side(self, left);
    return made;
}

bk_edit_spot bk_edit_measure_spot(bk_edit_measure *self, bk_byte place, bk_affinity affinity) {
    const bk_vertical_asked asked = {.place = place, .affinity = affinity};
    bk_box box = {.height = 0};
    const bk_view_place seen = bk_vertical_place(self->projection, &asked, &box);
    const bk_view_row row = bk_projection_row(self->projection, seen.row);
    const bk_row_letters letters = measure_row(self, &row);
    BK_ASSERT(box.height > 0);
    BK_ASSERT(self->row_bytes_max > 0);
    const bk_row_order *order = measure_order(self, &row);
    uint32_t left = 0;
    if (order == NULL) left = measure_before(self, &letters, seen.at);
    if (order != NULL) {
        left = bk_pixels_of(bk_row_order_x(order, seen.at, &self->is_rough), self->units);
    }
    return (bk_edit_spot){.top = box.top + self->space_top,
        .left = measure_side(self, left),
        .height = box.height,
        .row = seen.row};
}

bk_edit_gap bk_edit_measure_gap(bk_edit_measure *self, bk_byte place, uint32_t width) {
    const bk_view_place seen = bk_projection_place_of(
        self->projection, place, BK_AFFINITY_LEFT_OF_HINT);
    const bk_view_row row = bk_projection_row(self->projection, seen.row);
    const bk_row_letters letters = measure_row(self, &row);
    const bk_row_order *order = measure_order(self, &row);
    BK_ASSERT(seen.at <= row.bytes);
    BK_ASSERT(self->units > 0);
    if (order == NULL) {
        return (bk_edit_gap){.left = measure_before(self, &letters, seen.at), .width = width};
    }
    // The row does not move at the side of its line, so the room opens to the other one.
    const bk_row_order_gap room = bk_row_order_gap_at(order, seen.at, &self->is_rough);
    bk_edit_gap gap = {.left = bk_pixels_of(room.left, self->units),
        .width = width,
        .is_from_right = room.is_from_right};
    if (!bk_row_order_is_from_right(order)) return gap;
    const uint32_t right = bk_pixels_of(room.right, self->units);
    gap.left = right > width ? right - width : 0;
    gap.width = right - gap.left;
    return gap;
}

bk_edit_parts bk_edit_measure_parts(
    bk_edit_measure *self, uint32_t row, bk_byte start, bk_byte end) {
    const bk_view_place from = bk_projection_place_of(
        self->projection, start, BK_AFFINITY_RIGHT_OF_HINT);
    const bk_view_place to = bk_projection_place_of(
        self->projection, end, BK_AFFINITY_LEFT_OF_HINT);
    const bk_box box = bk_vertical_row(self->projection, row);
    const bk_view_row own = bk_projection_row(self->projection, row);
    BK_ASSERT(start.at <= end.at);
    BK_ASSERT(box.height > 0);
    const uint32_t first = from.row == own.row ? from.at : 0;
    const bk_row_order *order = measure_order(self, &own);
    if (order != NULL) {
        const uint32_t last = to.row == own.row ? to.at : own.bytes;
        const uint32_t most = last > first ? last : first;
        const bk_row_order_box all = bk_row_order_around(order, first, most, &self->is_rough);
        return (bk_edit_parts){.all = measure_turn(self, bk_pixels_of(all.left, self->units),
                                   bk_pixels_of(all.right, self->units), &box),
            .boxes = bk_row_order_boxes_of(order, first, most, &self->is_rough),
            .is_ordered = true};
    }
    const bk_row_letters letters = measure_row(self, &own);
    const uint32_t left = measure_before(self, &letters, first);
    const uint32_t right = measure_before(
        self, &letters, to.row == own.row ? to.at : letters.bytes);
    return (bk_edit_parts){.all = measure_turn(self, left, right > left ? right : left, &box)};
}

bool bk_edit_measure_next(
    const bk_edit_measure *self, bk_edit_parts *parts, bk_edit_stretch *part) {
    BK_ASSERT(parts->all.height > 0);
    BK_ASSERT(!parts->is_ordered || self->order != NULL);
    if (parts->is_over) return false;
    if (!parts->is_ordered) {
        parts->is_over = true;
        *part = parts->all;
        return true;
    }
    bk_row_order_box box;
    if (!bk_row_order_boxes_next(self->order, &parts->boxes, &box)) return false;
    const bk_box own = {.top = parts->all.top - self->space_top, .height = parts->all.height};
    *part = measure_turn(
        self, bk_pixels_of(box.left, self->units), bk_pixels_of(box.right, self->units), &own);
    return true;
}

bk_edit_stretch bk_edit_measure_stretch(
    bk_edit_measure *self, uint32_t row, bk_byte start, bk_byte end) {
    const bk_edit_parts parts = bk_edit_measure_parts(self, row, start, end);
    BK_ASSERT(parts.all.height > 0);
    BK_ASSERT(parts.all.left <= parts.all.right);
    return parts.all;
}

bk_edit_stretch bk_edit_measure_row(bk_edit_measure *self, uint32_t row, uint32_t *start) {
    const bk_box box = bk_vertical_row(self->projection, row);
    const bk_view_row own = bk_projection_row(self->projection, row);
    const bk_row_letters letters = measure_row(self, &own);
    BK_ASSERT(start != NULL);
    BK_ASSERT(box.height > 0);
    *start = bk_row_text_range(self->projection, &own, letters.bytes).start;
    const bk_row_order *order = measure_order(self, &own);
    if (order != NULL) {
        return measure_turn(self, bk_pixels_of(order->left, self->units),
            bk_pixels_of(order->right, self->units), &box);
    }
    return measure_turn(self, measure_before(self, &letters, 0),
        measure_before(self, &letters, letters.bytes), &box);
}

static bk_byte measure_line_start(const bk_edit_measure *self, uint32_t line) {
    BK_ASSERT(self->projection->document != NULL);
    const bk_reader reader = bk_document_reader(self->projection->document);
    BK_ASSERT(line <= bk_reader_end(&reader).of[BK_SUM_BREAKS]);
    return (bk_byte){bk_reader_line(&reader, (bk_line){line}).start};
}

bk_edit_rows bk_edit_measure_line(bk_edit_measure *self, uint32_t line) {
    BK_ASSERT(bk_projection_is_seen(self->projection, (bk_line){line}));
    const bk_byte start = measure_line_start(self, line);
    const uint32_t first = bk_projection_place_of(self->projection, start, BK_AFFINITY_LEFT).row;
    const uint32_t rows = bk_projection_line_rows(self->projection, (bk_line){line});
    BK_ASSERT(rows > 0);
    const bk_box top = bk_vertical_row(self->projection, first);
    const bk_box last = rows > 1U ? bk_vertical_row(self->projection, first + rows - 1U) : top;
    return (bk_edit_rows){.top = top.top + self->space_top,
        .bottom = last.top + last.height + self->space_top,
        .first = first,
        .height = top.height};
}

uint32_t bk_edit_measure_indent(bk_edit_measure *self, uint32_t line, uint32_t blanks) {
    const bk_byte start = measure_line_start(self, line);
    const bk_edit_spot spot = bk_edit_measure_spot(
        self, (bk_byte){start.at + blanks}, BK_AFFINITY_LEFT_OF_HINT);
    const bk_view_row row = bk_projection_row(self->projection, spot.row);
    const bk_row_letters letters = measure_row(self, &row);
    const bk_row_order *order = measure_order(self, &row);
    BK_ASSERT(row.line == line);
    if (order == NULL) return spot.left;
    // The blanks go to the side of the line, and the first letter may go to the other one.
    const bk_view_place seen = bk_projection_place_of(
        self->projection, (bk_byte){start.at + blanks}, BK_AFFINITY_LEFT_OF_HINT);
    const uint32_t before = bk_pixels_of(row.start_width, self->units);
    const uint32_t width = measure_before(self, &letters, seen.at);
    const uint32_t own = width > before ? width - before : 0;
    const uint32_t left = bk_pixels_of(order->left, self->units);
    const uint32_t right = bk_pixels_of(order->right, self->units);
    BK_ASSERT(own <= right - left);
    return measure_side(self, bk_row_order_is_from_right(order) ? right - own : left + own);
}

bool bk_edit_measure_is_from_right(bk_edit_measure *self, uint32_t line) {
    const bk_byte start = measure_line_start(self, line);
    const uint32_t first = bk_projection_place_of(self->projection, start, BK_AFFINITY_LEFT).row;
    const bk_view_row row = bk_projection_row(self->projection, first);
    const bk_row_order *order = measure_order(self, &row);
    BK_ASSERT(row.line == line);
    BK_ASSERT(self->units > 0);
    return order != NULL && bk_row_order_is_from_right(order);
}

static uint32_t measure_line_width(bk_edit_measure *self, uint32_t line) {
    const bk_byte start = measure_line_start(self, line);
    const uint32_t first = bk_projection_place_of(self->projection, start, BK_AFFINITY_LEFT).row;
    const uint32_t rows = bk_projection_line_rows(self->projection, (bk_line){line});
    BK_ASSERT(rows > 0);
    uint32_t widest = 0;
    for (uint32_t index = 0; index < rows && index < BK_EDIT_MEASURE_ROWS_MAX; index += 1) {
        const bk_view_row row = bk_projection_row(self->projection, first + index);
        const bk_row_letters letters = measure_row(self, &row);
        const bk_row_order *order = measure_order(self, &row);
        const uint32_t left = order != NULL ? bk_pixels_of(order->left, self->units) : 0;
        const uint32_t right = order != NULL ? bk_pixels_of(order->right, self->units)
                                             : measure_before(self, &letters, letters.bytes);
        const uint32_t end = self->axis == 0 ? right : measure_side(self, left);
        if (end > widest) widest = end;
    }
    BK_ASSERT(widest < UINT32_MAX);
    return widest;
}

uint32_t bk_edit_measure_widest(bk_edit_measure *self, uint32_t first, uint32_t end) {
    uint32_t widest = 0;
    uint32_t line = first;
    BK_ASSERT(first <= end);
    // The hidden ones do not count, however many there are.
    for (uint32_t count = 0; count < BK_EDIT_MEASURE_LINES_MAX; count += 1) {
        if (line < end) line = bk_projection_line_seen(self->projection, line, false);
        if (line >= end) break;
        const uint32_t width = measure_line_width(self, line);
        if (width > widest) widest = width;
        line += 1U;
    }
    BK_ASSERT(widest < UINT32_MAX);
    return widest;
}

uint64_t bk_edit_measure_text(bk_edit_measure *self, bk_name text, uint64_t before) {
    BK_ASSERT(text.text != NULL || text.size == 0);
    BK_ASSERT(self->projection != NULL);
    if (text.size == 0) return 0;
    return bk_line_text_width(
        &self->projection->rules, text.text, text.size, before, &self->is_rough);
}

#include "view/showing.h"

#include "base/assert.h"
#include "base/divide.h"
#include "base/units.h"
#include "edit/cursor.h"
#include "edit/rows.h"
#include "text/blocks.h"
#include "text/document.h"
#include "text/marks.h"
#include "text/positions.h"
#include "text/reader.h"
#include "view/projection.h"
#include "view/row_order.h"
#include "view/row_text.h"
#include "view/scroll.h"

#include <stdbool.h>
#include <stddef.h>
#include <stdint.h>

// Nothing is so wide, and with it nothing wraps around.
#define PIXELS_MAX (UINT32_MAX / 8U)

uint32_t bk_pixels_of(uint64_t width, uint32_t units) {
    BK_ASSERT(units > 0);
    BK_ASSERT(width <= UINT64_MAX - units);
    const uint64_t pixels = bk_divide(width + (units / 2U), units).whole;
    return pixels < PIXELS_MAX ? (uint32_t)pixels : PIXELS_MAX;
}

typedef struct showing_work {
    bk_scroll *scroll;
    const bk_row_room *room;
    bk_reader reader;
    bk_scroll_window window;
    bk_view_row row; // The one whose letters are in the room.
    uint32_t bytes;
    bool has_row;
    bool is_rough;
} showing_work;

static bk_byte byte_of(const bk_reader *reader, bk_spot spot) {
    const uint32_t start = bk_line_start(reader, spot.line).of[BK_SUM_BYTES];
    BK_ASSERT(spot.column <= UINT32_MAX - start);
    BK_ASSERT(bk_reader_is_place(reader, (uint64_t)start + spot.column));
    return (bk_byte){start + spot.column};
}

// Where the selections start and end, all together.
static bk_mark_range range_of(const bk_reader *reader, const bk_showing *showing) {
    BK_ASSERT(showing->count > 0);
    bk_spot first = bk_selection_first(&showing->selections[0]);
    bk_spot last = bk_selection_last(&showing->selections[0]);
    for (uint32_t index = 1; index < showing->count; index += 1) {
        const bk_spot start = bk_selection_first(&showing->selections[index]);
        const bk_spot end = bk_selection_last(&showing->selections[index]);
        if (bk_spot_compare(start, first) < 0) first = start;
        if (bk_spot_compare(end, last) > 0) last = end;
    }
    BK_ASSERT(bk_spot_compare(first, last) <= 0);
    return (bk_mark_range){.start = byte_of(reader, first).at, .end = byte_of(reader, last).at};
}

// A part of a row.
typedef struct showing_part {
    uint32_t row;
    uint32_t start;
    uint32_t end;
    bool is_one_row;
} showing_part;

static showing_part part_of(showing_work *work, const bk_selection *selection, uint32_t aside) {
    bk_projection *projection = work->scroll->projection;
    const bk_byte first = byte_of(&work->reader, bk_selection_first(selection));
    const bk_byte last = byte_of(&work->reader, bk_selection_last(selection));
    BK_ASSERT(first.at <= last.at);
    if (first.at == last.at) {
        const bk_view_place place = bk_projection_place_aside(projection, first, aside);
        return (showing_part){
            .row = place.row, .start = place.at, .end = place.at, .is_one_row = true};
    }
    const bk_view_place start = bk_projection_place_of(projection, first, BK_AFFINITY_RIGHT);
    bk_view_place end = bk_projection_place_of(projection, last, BK_AFFINITY_LEFT);
    // All of it is hidden, and the line above ends with a hint: they are at each side of it.
    if (end.row < start.row || (end.row == start.row && end.at < start.at)) end = start;
    BK_ASSERT(start.row <= end.row);
    return (showing_part){
        .row = start.row, .start = start.at, .end = end.at, .is_one_row = start.row == end.row};
}

// Where a part of a row is on the screen, from its first letter to the last one.
static bk_scroll_columns part_columns(showing_work *work, const showing_part *part) {
    const uint32_t row = part->row;
    const bk_projection *projection = work->scroll->projection;
    BK_ASSERT(row >= work->window.first);
    BK_ASSERT(row <= work->window.last);
    // The projection may have another line at hand by now.
    const bk_view_row view = bk_projection_row(work->scroll->projection, row);
    if (!work->has_row || work->row.row != row) {
        work->bytes = bk_row_text_copy(projection, &view, work->room->text, work->room->bytes_max);
        work->row = view;
        work->has_row = true;
    }
    const bk_row_letters letters = {
        .projection = projection, .row = &view, .text = work->room->text, .bytes = work->bytes};
    const uint32_t start = part->start < view.bytes ? part->start : view.bytes;
    const uint32_t end = part->end < view.bytes ? part->end : view.bytes;
    bk_row_order *order = work->room->order;
    bk_row_order_box box;
    if (order != NULL && bk_row_order_open(order, &view, &work->is_rough)) {
        box = bk_row_order_around(order, start, end, &work->is_rough);
    } else {
        box.left = bk_row_width_before(&letters, start, &work->is_rough);
        box.right = bk_row_width_before(&letters, end, &work->is_rough);
    }
    return (bk_scroll_columns){.start = bk_pixels_of(box.left, work->room->units),
        .end = bk_pixels_of(box.right, work->room->units)};
}

static bool row_is_seen(const showing_work *work, uint32_t row) {
    BK_ASSERT(work->window.first <= work->window.last);
    BK_ASSERT(row < bk_projection_rows(work->scroll->projection));
    return row >= work->window.first && row <= work->window.last;
}

// The columns that all of them take, or false if they are not in one row each, or not seen. Many
// cursors in a row are measured once, from the first one to the last one.
static bool columns_find(
    showing_work *work, const bk_showing *showing, bk_scroll_columns *columns) {
    showing_part last = {.is_one_row = false};
    columns->start = PIXELS_MAX;
    columns->end = 0;
    BK_ASSERT(showing->count > 0);
    for (uint32_t index = 0; index <= showing->count; index += 1) {
        showing_part part = {.is_one_row = false};
        if (index < showing->count) {
            part = part_of(work, &showing->selections[index], showing->aside);
            if (!part.is_one_row || !row_is_seen(work, part.row)) return false;
            if (last.is_one_row && last.row == part.row) {
                if (part.start < last.start) last.start = part.start;
                if (part.end > last.end) last.end = part.end;
                continue;
            }
        }
        if (last.is_one_row) {
            const bk_scroll_columns own = part_columns(work, &last);
            if (own.start < columns->start) columns->start = own.start;
            if (own.end > columns->end) columns->end = own.end;
        }
        last = part;
    }
    BK_ASSERT(columns->start <= columns->end);
    return true;
}

void bk_showing_do(
    bk_scroll *scroll, const bk_showing *showing, const bk_row_room *room, bool *is_rough) {
    BK_ASSERT(showing->count > 0);
    BK_ASSERT(showing->is_cursors || showing->count == 1);
    BK_ASSERT(room->bytes_max > 0);
    showing_work work = {.scroll = scroll, .room = room};
    work.reader = bk_document_reader(scroll->projection->document);
    bk_scroll_target target = {.range = range_of(&work.reader, showing),
        .kind = showing->kind,
        .is_cursors = showing->is_cursors,
        .is_minimal = showing->is_minimal,
        .is_mouse = showing->is_mouse};
    if (target.range.start == target.range.end) target.aside = showing->aside;
    bk_scroll_reveal(scroll, &target);
    work.window = bk_scroll_window_get(scroll);
    if (showing->is_vertical) return;
    if (!showing->is_cursors && !part_of(&work, showing->selections, showing->aside).is_one_row) {
        // Most of what is in several rows is seen from their start.
        bk_scroll_left_set(scroll, 0);
        return;
    }
    bk_scroll_columns columns = {.space_left = showing->space_left,
        .space_right = showing->space_right,
        .is_cursors = showing->is_cursors,
        .is_minimal = showing->is_minimal};
    if (columns_find(&work, showing, &columns)) bk_scroll_reveal_columns(scroll, &columns);
    *is_rough = *is_rough || work.is_rough;
}

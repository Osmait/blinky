// The part of `blinky.h` about what a view paints: its frames, where a place of the text is on the
// screen and what is under a pixel, the ruler and the lanes of the margin.
#define BLK_UNSTABLE
#include "blinky.h"

#include "api/convert.h"
#include "api/view.h"
#include "base/app_structs.h"
#include "base/assert.h"
#include "base/divide.h"
#include "base/seen.h"
#include "base/units.h"
#include "edit/cursor.h"
#include "edit/rows.h"
#include "edit/spots.h"
#include "text/document.h"
#include "text/marks.h"
#include "text/positions.h"
#include "text/reader.h"
#include "view/frame.h"
#include "view/heights.h"
#include "view/lanes.h"
#include "view/layers.h"
#include "view/projection.h"
#include "view/reader_page.h"
#include "view/row_marks.h"
#include "view/row_order.h"
#include "view/row_pieces.h"
#include "view/row_text.h"
#include "view/ruler.h"
#include "view/scroll.h"
#include "view/showing.h"
#include "view/vertical.h"

#include <stdbool.h>
#include <stddef.h>
#include <stdint.h>

_Static_assert(BLK_FRAME_ROW_IS_LAST == BK_FRAME_ROW_IS_LAST, "the same number");
_Static_assert(BLK_FRAME_ROW_IS_CUT == BK_FRAME_ROW_IS_CUT, "the same number");
_Static_assert(BLK_FRAME_ROW_IS_LATE == BK_FRAME_ROW_IS_LATE, "the same number");
_Static_assert(BLK_FRAME_ROW_MOVES_LETTERS == BK_FRAME_ROW_MOVES_LETTERS, "the same number");
_Static_assert(BLK_FRAME_ROW_IS_FINAL == BK_FRAME_ROW_IS_FINAL, "the same number");
_Static_assert(BLK_FRAME_ROW_IS_ORDERED == BK_FRAME_ROW_IS_ORDERED, "the same number");
_Static_assert(BLK_FRAME_ROW_FROM_RIGHT == BK_FRAME_ROW_FROM_RIGHT, "the same number");
_Static_assert(BLK_PIECE_BLANKS == BK_PIECE_BLANKS, "the same number");
_Static_assert(BLK_PIECE_CONTROL == BK_PIECE_CONTROL, "the same number");
_Static_assert(BLK_PIECE_BEFORE == BK_PIECE_BEFORE, "the same number");
_Static_assert(BLK_PIECE_AFTER == BK_PIECE_AFTER, "the same number");
_Static_assert(BLK_PIECE_WIDTH == BK_PIECE_WIDTH, "the same number");
_Static_assert(BLK_PIECE_NO_TYPE == BK_PIECE_NO_TOKEN, "the same number");
_Static_assert(BLK_ROW_STARTS == BK_ROW_STARTS, "the same number");
_Static_assert(BLK_ROW_ENDS == BK_ROW_ENDS, "the same number");
_Static_assert(BLK_ROW_IS_HIDDEN == BK_ROW_IS_HIDDEN, "the same number");

// The widest row only grows, unless all of them were painted, as `ViewLines` of Monaco does.
static void widest_take(api_view *self, const bk_frame *made) {
    const uint32_t units = self->settings.units;
    BK_ASSERT(units > 0);
    BK_ASSERT(made->widest <= UINT64_MAX - units);
    const uint64_t pixels = bk_divide(made->widest + units - 1U, units).whole;
    const uint32_t widest = pixels < UINT32_MAX / 2U ? (uint32_t)pixels : UINT32_MAX / 2U;
    const uint32_t rows = bk_projection_rows(&self->projection);
    const bool is_all = made->rows_count == rows;
    if (is_all || widest > self->scroll.widest) bk_scroll_widest_set(&self->scroll, widest);
}

blk_frame bk_api_frame_of(const api_view *self, const bk_frame *made) {
    BK_ASSERT(made != NULL);
    BK_ASSERT(self->projection.document != NULL);
    return (blk_frame){.left_out = made->left_out,
        .scroll_top = made->window.top,
        .scroll_left = bk_scroll_left(&self->scroll),
        .is_late = made->is_late ? 1U : 0U,
        .rows_count = made->rows_count,
        .text_bytes = made->text_bytes,
        .pieces_count = made->pieces.items_count,
        .looks_count = made->pieces.looks_count,
        .decorations_count = made->decorations_count,
        .zones_count = made->zones_count,
        .selections_count = made->selections_count,
        .cursors_count = made->cursors_count,
        .rows = made->rows,
        .text = made->text,
        .pieces = made->pieces.items,
        .looks = made->pieces.looks,
        .decorations = made->decorations,
        .zones = made->zones,
        .selections = made->selections,
        .cursors = made->cursors,
        .widths_left_out = made->widths_left_out};
}

// The next frame, or NULL if some width is missing.
static const bk_frame *api_frame_make(api_view *self, const bk_frame_source *source) {
    BK_ASSERT(source->scroll == &self->scroll);
    const bk_frame *made = bk_frames_next(&self->frames, source);
    if (made == NULL) return NULL;
    widest_take(self, made);
    BK_ASSERT(!bk_projection_is_rough(&self->projection));
    // A wider row brings the bar of below, and then the end of the text is at another height.
    if (bk_scroll_top(&self->scroll) == made->window.top) return made;
    made = bk_frames_next(&self->frames, source);
    if (made != NULL) widest_take(self, made);
    return made;
}

bk_frame_source bk_api_frame_source(api_view *self, api_frame_parts *parts) {
    BK_ASSERT(parts != NULL);
    BK_ASSERT(self->editor != NULL);
    parts->layers = bk_api_view_layers(self);
    const bool has_looks = bk_api_view_bracket_looks(self, &parts->looks);
    parts->order = bk_api_view_order_rules(self);
    return (bk_frame_source){.scroll = &self->scroll,
        .units = self->settings.units,
        .decorations = self->decorations,
        .layers = parts->layers.layers,
        .layers_count = parts->layers.count,
        .colours = self->editor->tokens.colours,
        .given = {self->given[0], self->given[1]},
        .brackets = has_looks ? &parts->looks : NULL,
        .affinity = BK_AFFINITY_NONE,
        .order = self->order.bytes_max > 0 ? &self->order : NULL,
        .order_rules = &parts->order};
}

// `lines_spent` lines were coloured for the brackets, and `is_waiting` says that some still wait.
static blk_result api_frame_give(
    api_view *self, uint32_t lines_spent, bool is_waiting, blk_frame *frame) {
    BK_ASSERT(lines_spent <= self->settings.colour_lines);
    if (!bk_api_view_settle(self)) return BLK_NEEDS_WIDTHS;
    const bk_scroll_state before = bk_scroll_state_get(&self->scroll);
    const uint32_t count = bk_api_view_selections(self);
    api_frame_parts parts;
    bk_frame_source source = bk_api_frame_source(self, &parts);
    source.selections = self->selections;
    source.selections_count = count;
    source.asides = self->asides;
    source.lines_spent = lines_spent;
    const bk_frame *made = api_frame_make(self, &source);
    if (made == NULL) {
        bk_scroll_state_set(&self->scroll, &before);
        return BLK_NEEDS_WIDTHS;
    }
    // What the frame before this one showed is not of this one.
    if (self->shown.is_framed) self->shown = (api_shown){.widest = before.widest};
    self->shown.is_framed = true;
    self->shown.has_left_out = made->widths_left_out > 0;
    blk_frame own = bk_api_frame_of(self, made);
    if (is_waiting || bk_api_view_pairs_are_old(self)) own.is_late = 1;
    bk_app_frame_write(frame, &own);
    return BLK_OK;
}

blk_result blk_view_frame(blk_view *view, blk_frame *frame) {
    api_view *self = bk_api_view(view);
    BK_ASSERT(frame != NULL);
    const blk_result known = bk_app_frame_fits(frame);
    if (known != BLK_OK) return known;
    uint32_t lines = self->settings.colour_lines;
    const bool is_waiting = bk_api_view_pairs_show(self, &lines);
    const uint32_t spent = self->settings.colour_lines - lines;
    const blk_result result = api_frame_give(self, spent, is_waiting, frame);
    bk_api_view_pairs_shown(self);
    return result;
}

blk_result blk_view_info_get(blk_view *view, blk_view_info *info) {
    api_view *self = bk_api_view(view);
    BK_ASSERT(info != NULL);
    const blk_result known = bk_app_view_info_fits(info);
    if (known != BLK_OK) return known;
    if (!bk_api_view_settle(self)) return BLK_NEEDS_WIDTHS;
    const bk_scroll_state before = bk_scroll_state_get(&self->scroll);
    // What is seen is measured first, so it is not a guess here.
    const uint64_t top = bk_scroll_window_get(&self->scroll).top;
    if (bk_projection_is_rough(&self->projection)) {
        bk_scroll_state_set(&self->scroll, &before);
        return BLK_NEEDS_WIDTHS;
    }
    const blk_view_info own = {.rows_count = bk_projection_rows(&self->projection),
        .height = bk_scroll_height(&self->scroll),
        .scroll_top = top,
        .width = bk_scroll_width(&self->scroll),
        .scroll_left = bk_scroll_left(&self->scroll),
        .columns_seen = self->wrap.columns_seen,
        .wrap_column = self->wrap.column,
        .is_wrapping_at_width = self->wrap.is_at_width ? 1U : 0U,
        .page_size = self->page_size,
        .zones_width = self->projection.heights.zones_width,
        .rows_seen = self->settings.height / self->settings.row_height};
    bk_app_view_info_write(info, &own);
    BK_ASSERT(own.rows_count > 0);
    return BLK_OK;
}

// Places -----------------------------------------------------------------------------------------

// The letters of a row, which are valid until somebody asks for another one.
static bk_row_letters api_row_letters(api_view *self, const bk_view_row *row, uint32_t bytes_max) {
    BK_ASSERT(bytes_max <= self->row_bytes_max);
    BK_ASSERT(self->projection.line.line == row->line);
    const uint32_t bytes = bk_row_text_copy(&self->projection, row, self->row_text, bytes_max);
    BK_ASSERT(bytes <= row->bytes);
    return (bk_row_letters){
        .projection = &self->projection, .row = row, .text = self->row_text, .bytes = bytes};
}

// A pixel of the screen, from the start of everything.
static uint64_t pixel_of(uint64_t scrolled, int32_t pixel) {
    BK_ASSERT(scrolled <= INT64_MAX / 2);
    const int64_t at = (int64_t)scrolled + pixel;
    BK_ASSERT(at <= INT64_MAX / 2 + INT32_MAX);
    return at < 0 ? 0 : (uint64_t)at;
}

typedef enum hit_side { HIT_ROW, HIT_BEFORE, HIT_AFTER } hit_side;

// On which side of the text a pixel is, as Monaco: over the text, over the screen or at its left it
// is before, and under them, or at the right of the screen, after. The sides of a row from right to
// left are the other ones.
static hit_side hit_side_of(
    const api_view *self, int32_t x, int32_t y, uint64_t down, bool is_from_right) {
    const blk_view_settings *settings = &self->settings;
    BK_ASSERT(settings->narrow > 0);
    BK_ASSERT(down <= INT64_MAX);
    if (y < 0 || down < settings->space_top) return HIT_BEFORE;
    if (y >= (int64_t)settings->height) return HIT_AFTER;
    // Also under the last row, where it is the start of that row.
    if (x < 0) return is_from_right ? HIT_AFTER : HIT_BEFORE;
    if (x >= (int64_t)settings->width) return is_from_right ? HIT_BEFORE : HIT_AFTER;
    const uint64_t height = down - settings->space_top;
    return height >= bk_vertical_height(&self->projection) ? HIT_AFTER : HIT_ROW;
}

// What is at a place of a row that goes to the right.
static bk_row_order_hit row_hit(
    api_view *self, const bk_view_row *row, uint64_t width, bool *is_rough) {
    const bk_row_letters letters = api_row_letters(self, row, self->row_bytes_max);
    BK_ASSERT(letters.bytes <= row->bytes);
    BK_ASSERT(is_rough != NULL);
    return (bk_row_order_hit){.at = bk_row_at_width(&letters, width, is_rough),
        .width = width,
        .is_past = width > bk_row_width(&letters, is_rough)};
}

// What is at a place of the screen, once.
static void hit_find(api_view *self, int32_t x, int32_t y, blk_view_hit *hit, bool *is_rough) {
    bk_projection *projection = &self->projection;
    BK_ASSERT(self->settings.narrow > 0);
    const uint64_t down = pixel_of(bk_scroll_top(&self->scroll), y);
    const uint32_t space = self->settings.space_top;
    const uint64_t height = down > space ? down - space : 0;
    const bk_vertical_spot spot = bk_vertical_at(projection, height);
    const bk_view_row row = bk_projection_row(projection, spot.row);
    bk_row_order *order = bk_api_view_order(self);
    const bool is_ordered = order != NULL && bk_row_order_open(order, &row, is_rough);
    const bool is_from_right = is_ordered && bk_row_order_is_from_right(order);
    const hit_side side = hit_side_of(self, x, y, down, is_from_right);
    const uint64_t width = pixel_of(bk_scroll_left(&self->scroll), x) * self->settings.units;
    const bk_row_order_hit seen = is_ordered ? bk_row_order_at(order, width, is_rough)
                                             : row_hit(self, &row, width, is_rough);
    uint32_t at = side == HIT_BEFORE ? 0 : row.bytes;
    if (side == HIT_ROW) at = seen.at;
    const bk_view_place stop = bk_projection_stop(
        projection, (bk_view_place){.row = row.row, .at = at}, BK_AFFINITY_NONE);
    const bk_byte place = bk_projection_text_at(projection, stop);
    const uint32_t aside = bk_projection_aside(projection, stop);
    const uint32_t narrow = self->settings.narrow;
    const uint64_t visible = bk_divide(seen.width + (narrow / 2U), narrow).whole;
    *hit = (blk_view_hit){.aside = aside,
        .place = place.at,
        .visible = visible < UINT32_MAX ? (uint32_t)visible : UINT32_MAX,
        .row = stop.row,
        .line = row.line,
        .is_past_row = seen.is_past ? 1U : 0U,
        .is_past_end = height >= bk_vertical_height(projection) ? 1U : 0U,
        .is_in_zone = spot.zone == BK_NO_ZONE ? 0U : 1U};
    if (hit->is_in_zone == 1U) hit->zone = bk_marks_at(&projection->heights.zones, spot.zone);
    BK_ASSERT(hit->row == stop.row);
}

blk_result blk_view_hit_get(blk_view *view, int32_t x, int32_t y, blk_view_hit *hit) {
    api_view *self = bk_api_view(view);
    BK_ASSERT(hit != NULL);
    const blk_result known = bk_app_view_hit_fits(hit);
    if (known != BLK_OK) return known;
    if (!bk_api_view_settle(self)) return BLK_NEEDS_WIDTHS;
    bk_projection *projection = &self->projection;
    BK_ASSERT(projection->row_height > 0);
    bool is_rough = false;
    // Each thing that it looks at may move the rows of the ones before.
    blk_view_hit own = {.row = 0};
    bk_settling settling = {.turns = 0};
    while (bk_projection_is_moving(projection, &settling)) hit_find(self, x, y, &own, &is_rough);
    BK_ASSERT(own.row < bk_projection_rows(projection));
    if (is_rough || bk_projection_is_rough(projection)) return BLK_NEEDS_WIDTHS;
    bk_app_view_hit_write(hit, &own);
    return BLK_OK;
}

blk_result blk_view_box_get(blk_view *view, uint64_t place, uint32_t aside, blk_view_box *box) {
    api_view *self = bk_api_view(view);
    BK_ASSERT(box != NULL);
    const blk_result known = bk_app_view_box_fits(box);
    if (known != BLK_OK) return known;
    bk_projection *projection = &self->projection;
    if (!bk_api_range_is_good(projection->document, place, place)) return BLK_INVALID;
    if (!bk_api_view_settle(self)) return BLK_NEEDS_WIDTHS;
    const bk_vertical_asked asked = {.place = {(uint32_t)place}, .aside = aside};
    bool is_rough = false;
    bk_view_row row = {.row = 0};
    bk_box found = {.height = 0};
    uint64_t width = 0;
    uint32_t flags = 0;
    bk_settling settling = {.turns = 0};
    while (bk_projection_is_moving(projection, &settling)) {
        const bk_view_place seen = bk_vertical_place(projection, &asked, &found);
        row = bk_projection_row(projection, seen.row);
        bk_row_order *order = bk_api_view_order(self);
        if (order != NULL && bk_row_order_open(order, &row, &is_rough)) {
            const uint32_t at = seen.at < order->bytes ? seen.at : order->bytes;
            width = bk_row_order_x_near(order, at, &order->near, &is_rough);
            flags = bk_row_order_letter_is_from_right(order, at) ? BLK_BOX_IS_FROM_RIGHT : 0U;
            if (bk_row_order_is_from_right(order)) flags |= BLK_BOX_LINE_FROM_RIGHT;
            continue;
        }
        const bk_row_letters letters = api_row_letters(self, &row, self->row_bytes_max);
        const uint32_t at = seen.at < letters.bytes ? seen.at : letters.bytes;
        width = bk_row_width_before(&letters, at, &is_rough);
        flags = 0;
    }
    if (is_rough || bk_projection_is_rough(projection)) return BLK_NEEDS_WIDTHS;
    const blk_view_box own = {.left = bk_pixels_of(width, self->settings.units),
        .top = found.top + self->settings.space_top,
        .height = found.height,
        .row = row.row,
        .flags = flags};
    bk_app_view_box_write(box, &own);
    BK_ASSERT(own.height > 0);
    return BLK_OK;
}

blk_result blk_view_letters(blk_view *view, uint32_t row, uint32_t first, blk_row_letter *letters,
    uint32_t letters_max, uint32_t *count) {
    api_view *self = bk_api_view(view);
    BK_ASSERT(count != NULL);
    BK_ASSERT(letters != NULL || letters_max == 0);
    *count = 0;
    if (!bk_api_view_settle(self)) return BLK_NEEDS_WIDTHS;
    bk_projection *projection = &self->projection;
    const uint32_t bytes_max = self->frames.options.row_bytes_max; // As a frame.
    bool is_rough = false;
    bk_settling settling = {.turns = 0};
    while (bk_projection_is_moving(projection, &settling)) {
        if (row >= bk_projection_rows(projection)) return BLK_INVALID;
        const bk_view_row found = bk_projection_row(projection, row);
        const bk_row_letters own = api_row_letters(self, &found, bytes_max);
        *count = bk_row_letters_copy(&own, first, letters, letters_max, &is_rough);
        bk_row_order *order = bk_api_view_order(self);
        if (order == NULL || !bk_row_order_open(order, &found, &is_rough)) continue;
        const uint32_t left = *count > first ? *count - first : 0;
        bk_row_order_letters(order, letters, left < letters_max ? left : letters_max);
    }
    if (is_rough || bk_projection_is_rough(projection)) return BLK_NEEDS_WIDTHS;
    return BLK_OK;
}

blk_result blk_view_reader_page(blk_view *view, uint32_t rows, blk_reader_page *page) {
    api_view *self = bk_api_view(view);
    BK_ASSERT(page != NULL);
    const blk_result known = bk_app_reader_page_fits(page);
    if (known != BLK_OK) return known;
    if (rows == 0) return BLK_INVALID;
    if (!bk_api_view_settle(self)) return BLK_NEEDS_WIDTHS;
    (void)bk_api_view_selections(self);
    const bk_reader reader = bk_document_reader(self->projection.document);
    const bk_selection *own = &self->selections[0];
    const uint32_t anchor = (uint32_t)bk_spot_byte(&reader, own->anchor);
    const uint32_t cursor = (uint32_t)bk_spot_byte(&reader, own->place);
    const bk_mark_range selection = {
        .start = anchor < cursor ? anchor : cursor, .end = anchor < cursor ? cursor : anchor};
    const bk_reader_page found = bk_reader_page_of(&self->projection, selection, rows);
    if (bk_projection_is_rough(&self->projection)) return BLK_NEEDS_WIDTHS;
    const blk_reader_page made = {.rows_before = found.rows_before,
        .start = found.text.start,
        .end = found.text.end,
        .selection = {.anchor = anchor, .cursor = cursor},
        .skipped_start = found.skipped.start,
        .skipped_end = found.skipped.end,
        .is_last_line_empty = found.is_last_line_empty ? 1U : 0U};
    bk_app_reader_page_write(page, &made);
    BK_ASSERT(made.start <= made.end);
    return BLK_OK;
}

// The ruler and the margin -----------------------------------------------------------------------

uint32_t blk_view_ruler(blk_view *view, uint32_t height, uint32_t height_min, blk_ruler_mark *marks,
    uint32_t marks_max) {
    api_view *self = bk_api_view(view);
    BK_ASSERT(marks != NULL || marks_max == 0);
    if (height == 0) return 0;
    const uint32_t pixels = height < BK_HEIGHT_MAX ? height : BK_HEIGHT_MAX;
    const uint32_t least = height_min > 0 ? height_min : 1U;
    const bk_ruler_options options = {
        .height = pixels, .height_min = least < pixels ? least : pixels};
    BK_ASSERT(options.height_min > 0);
    if (self->editor->version != self->editor->document->version) BK_SEEN(RULER_BEHIND);
    // The heights are the ones of the scroll bar. If a width is missing they are of before.
    (void)bk_api_view_settle(self);
    // As a frame, it does not wait for the brackets of all that a command changed.
    uint32_t lines = 0;
    (void)bk_api_view_pairs_show(self, &lines);
    const bk_layers layers = bk_api_view_layers(self);
    const uint32_t count = bk_ruler_marks(&self->scroll, &options, &layers, marks, marks_max);
    bk_api_view_pairs_shown(self);
    return count;
}

uint32_t blk_view_lanes(const blk_view *view, uint32_t *always) {
    const api_view *self = bk_api_view_const(view);
    BK_ASSERT(always != NULL);
    *always = 0;
    if (self->decorations == NULL) return 1;
    const bk_reader reader = bk_document_reader(self->projection.document);
    const bk_lanes lanes = bk_lanes_of(self->decorations, &reader, &self->frames.options.filter);
    BK_ASSERT(lanes.count > 0);
    *always = lanes.always;
    return lanes.count;
}

uint32_t blk_view_lanes_at(const blk_view *view, uint32_t line, uint32_t always) {
    const api_view *self = bk_api_view_const(view);
    if (self->decorations == NULL) return always;
    const bk_reader reader = bk_document_reader(self->projection.document);
    BK_ASSERT(bk_line_count(&reader) > 0);
    BK_ASSERT(self->frames.document == self->projection.document);
    if (line >= bk_line_count(&reader)) return 0;
    return bk_lanes_at(
        self->decorations, &reader, (bk_line){line}, &self->frames.options.filter, always);
}

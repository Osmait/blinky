// The part of `blinky.h` about rows in two directions: the order that the rest of a view asks for,
// their runs and the boxes of some letters.
#define BLK_UNSTABLE
#include "blinky.h"

#include "api/view.h"
#include "base/assert.h"
#include "view/frame.h"
#include "view/projection.h"
#include "view/row_order.h"
#include "view/row_text.h"

#include <stdbool.h>
#include <stddef.h>
#include <stdint.h>

_Static_assert(BLK_DIRECTION_FROM_LEFT == (uint32_t)BK_ROW_FROM_LEFT, "the same number");
_Static_assert(BLK_DIRECTION_FROM_RIGHT == (uint32_t)BK_ROW_FROM_RIGHT, "the same number");
_Static_assert(BLK_DIRECTION_BY_TEXT == (uint32_t)BK_ROW_BY_TEXT, "the same number");

bk_row_order_rules bk_api_view_order_rules(const api_view *self) {
    const blk_view_settings *settings = &self->settings;
    const bk_frame_options *painted = &self->frames.options;
    BK_ASSERT(self->editor != NULL);
    BK_ASSERT(settings->direction <= BLK_DIRECTION_BY_TEXT);
    // The bar is over the text, and a line from right to left ends at its left side.
    const uint32_t bar = settings->bar_width;
    const uint32_t width = settings->width > bar ? settings->width - bar : 0;
    return (bk_row_order_rules){.decorations = self->decorations,
        .filter = painted->filter,
        .colours = self->editor->tokens.colours,
        .given = {self->given[0], self->given[1]},
        .direction = (bk_row_direction)settings->direction,
        .row_bytes_max = painted->row_bytes_max,
        .width = (uint64_t)width * settings->units,
        .is_control_shown = painted->is_control_shown};
}

bk_row_order *bk_api_view_order(api_view *self) {
    BK_ASSERT(self->projection.document != NULL);
    BK_ASSERT(self->settings.units > 0);
    if (self->order.bytes_max == 0) return NULL;
    const bk_row_order_rules rules = bk_api_view_order_rules(self);
    bk_row_order_start(&self->order, &self->projection, &rules);
    return &self->order;
}

// A question about one row, and its answer: runs or boxes.
typedef struct row_question {
    uint32_t row;
    blk_row_range range; // Of the letters whose boxes are asked.
    blk_row_run *runs;
    blk_row_box *boxes;
    uint32_t first;
    uint32_t max;
    uint32_t count; // How many there are.
} row_question;

static void row_answer(row_question *asked, const bk_row_order_seen *seen) {
    BK_ASSERT(seen->left <= seen->right);
    BK_ASSERT(asked->runs == NULL || asked->boxes == NULL);
    const uint32_t index = asked->count;
    asked->count += 1;
    if (index < asked->first || index - asked->first >= asked->max) return;
    if (asked->boxes != NULL) {
        asked->boxes[index - asked->first] = (blk_row_box){
            .left = seen->left, .right = seen->right};
    }
    if (asked->runs != NULL) {
        asked->runs[index - asked->first] = (blk_row_run){
            .range = seen->range, .left = seen->left, .right = seen->right, .level = seen->level};
    }
}

// A row that goes to the right is one run, and some letters of it are one box.
static void row_plain(
    api_view *self, const bk_view_row *row, bool is_boxes, row_question *asked, bool *is_rough) {
    const uint32_t bytes_max = self->frames.options.row_bytes_max;
    const bk_row_letters letters = {.projection = &self->projection,
        .row = row,
        .text = self->row_text,
        .bytes = bk_row_text_copy(&self->projection, row, self->row_text, bytes_max)};
    BK_ASSERT(letters.bytes <= row->bytes);
    BK_ASSERT(is_rough != NULL);
    bk_row_order_seen seen = {.range = {.end = letters.bytes}};
    if (is_boxes) {
        if (asked->range.start >= letters.bytes) return;
        seen.range = asked->range;
        if (seen.range.end > letters.bytes) seen.range.end = letters.bytes;
    }
    seen.left = bk_row_width_before(&letters, seen.range.start, is_rough);
    seen.right = seen.range.end == letters.bytes
                     ? bk_row_width(&letters, is_rough)
                     : bk_row_width_before(&letters, seen.range.end, is_rough);
    if (!is_boxes || seen.left < seen.right) row_answer(asked, &seen);
}

static void row_ordered(bk_row_order *order, bool is_boxes, row_question *asked, bool *is_rough) {
    BK_ASSERT(order->is_ordered);
    BK_ASSERT(asked->count == 0);
    if (!is_boxes) {
        for (uint32_t index = 0; index < order->runs_count; index += 1) {
            const bk_row_order_seen seen = bk_row_order_run_seen(order, index);
            row_answer(asked, &seen);
        }
        return;
    }
    const bk_row_range range = {.start = asked->range.start, .end = asked->range.end};
    bk_row_order_boxes walk = bk_row_order_boxes_near(order, range, &order->near, is_rough);
    bk_row_order_box box;
    while (bk_row_order_boxes_next(order, &walk, &box)) {
        const bk_row_order_seen seen = {.left = box.left, .right = box.right};
        row_answer(asked, &seen);
    }
}

static blk_result row_ask(blk_view *view, bool is_boxes, row_question *asked) {
    api_view *self = bk_api_view(view);
    BK_ASSERT(asked->count == 0);
    BK_ASSERT(asked->range.start <= asked->range.end);
    if (!bk_api_view_settle(self)) return BLK_NEEDS_WIDTHS;
    bk_projection *projection = &self->projection;
    bool is_rough = false;
    bk_settling settling = {.turns = 0};
    while (bk_projection_is_moving(projection, &settling)) {
        asked->count = 0;
        if (asked->row >= bk_projection_rows(projection)) return BLK_INVALID;
        const bk_view_row row = bk_projection_row(projection, asked->row);
        bk_row_order *order = bk_api_view_order(self);
        if (order != NULL && bk_row_order_open(order, &row, &is_rough)) {
            row_ordered(order, is_boxes, asked, &is_rough);
        } else {
            row_plain(self, &row, is_boxes, asked, &is_rough);
        }
    }
    return is_rough || bk_projection_is_rough(projection) ? BLK_NEEDS_WIDTHS : BLK_OK;
}

blk_result blk_view_runs(blk_view *view, uint32_t row, uint32_t first, blk_row_run *runs,
    uint32_t runs_max, uint32_t *count) {
    BK_ASSERT(count != NULL);
    BK_ASSERT(runs != NULL || runs_max == 0);
    row_question asked = {.row = row, .runs = runs, .first = first, .max = runs_max};
    *count = 0;
    const blk_result result = row_ask(view, false, &asked);
    if (result == BLK_OK) *count = asked.count;
    return result;
}

blk_result blk_view_boxes(blk_view *view, uint32_t row, blk_row_range range, blk_row_box *boxes,
    uint32_t boxes_max, uint32_t *count) {
    BK_ASSERT(count != NULL);
    BK_ASSERT(boxes != NULL || boxes_max == 0);
    *count = 0;
    if (range.start > range.end) return BLK_INVALID;
    row_question asked = {.row = row, .range = range, .boxes = boxes, .max = boxes_max};
    const blk_result result = row_ask(view, true, &asked);
    if (result == BLK_OK) *count = asked.count;
    return result;
}

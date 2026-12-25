#include "large/window.h"

#include "base/assert.h"
#include "base/memory.h"
#include "blinky.h"
#include "blinky_large.h"
#include "large/pages.h"
#include "large/source.h"
#include "large/structs.h"

#include <stdbool.h>
#include <stddef.h>
#include <stdint.h>

#define SHOWN_USUAL 64U

uint32_t bk_large_shown_max(const bk_large_limits *limits) {
    BK_ASSERT(limits->page_bytes > 0);
    return SHOWN_USUAL + (4U * (limits->window_bytes / limits->page_bytes));
}

uint64_t bk_large_document_bytes(const bk_large_limits *limits) {
    BK_ASSERT(limits->window_bytes >= limits->page_bytes);
    // An edit may leave twice the window, and all of it may be changed while the old text is still
    // held. The last part is for the edits of one command, which leave their pieces apart.
    return (4U * (uint64_t)limits->window_bytes) + (limits->window_bytes / 2U) +
           bk_large_text_max(limits->page_bytes) + (1U << 20U);
}

uint32_t bk_large_window_start(const blk_large *large, uint32_t slot) {
    BK_ASSERT(slot <= large->shown_count);
    uint32_t start = 0;
    for (uint32_t index = 0; index < slot; index += 1) start += large->shown[index].text_bytes;
    return start;
}

uint32_t bk_large_window_slot(const blk_large *large, uint64_t place, uint32_t *start) {
    BK_ASSERT(large->shown_count > 0);
    BK_ASSERT(start != NULL);
    uint32_t slot = 0;
    *start = 0;
    while (slot + 1U < large->shown_count && place - *start >= large->shown[slot].text_bytes) {
        *start += large->shown[slot].text_bytes;
        slot += 1;
    }
    BK_ASSERT(place - *start <= large->shown[slot].text_bytes);
    return slot;
}

uint32_t bk_large_window_find(const blk_large *large, uint32_t index) {
    BK_ASSERT(large->shown_count <= large->shown_max);
    uint32_t slot = 0;
    while (slot < large->shown_count && large->shown[slot].index != index) slot += 1;
    return slot;
}

// The text is looked at now, and this is what the next edits are compared with.
static void window_seen(blk_large *large) {
    blk_document_info info = {.size = sizeof(info)};
    const blk_result known = blk_document_info_get(large->document, &info);
    BK_ASSERT(known == BLK_OK);
    large->version = info.version;
    if (large->before != NULL) blk_snapshot_release(large->before);
    // The place of the one that was released is free, and nobody else uses this document now.
    const blk_result taken = blk_snapshot_take(large->document, &large->before);
    BK_ASSERT(taken == BLK_OK);
}

static blk_result window_edit(blk_large *large, uint32_t start, uint32_t end, blk_piece text) {
    const blk_edit edit = {
        .start = start, .end = end, .text = text.text, .text_bytes = text.text_bytes};
    const blk_command command = {
        .size = sizeof(command), .flags = BLK_COMMAND_FORGETS, .edits = &edit, .count = 1};
    BK_ASSERT(start <= end);
    return blk_document_edit(large->document, &command, NULL);
}

blk_result bk_large_window_show(blk_large *large, uint32_t index) {
    if (bk_large_window_find(large, index) < large->shown_count) return BLK_OK;
    blk_piece text = {.text = NULL};
    blk_result result = bk_large_page_text(large, index, &text);
    if (result != BLK_OK) return result;
    result = window_edit(large, 0, bk_large_window_start(large, large->shown_count), text);
    if (result != BLK_OK) return result;
    large->shown[0] = (bk_large_shown){.index = index, .text_bytes = (uint32_t)text.text_bytes};
    large->shown_count = 1;
    window_seen(large);
    return BLK_OK;
}

// Moving a side at a time ------------------------------------------------------------------------

// What is at one side of the screen.
typedef struct window_side {
    uint32_t text_bytes; // Between the screen and the end of the window.
    uint32_t next;       // The page that would enter, or the count of the pages.
    bool is_end;
} window_side;

static window_side window_side_of(
    const blk_large *large, uint64_t start, uint64_t end, bool is_end) {
    const bk_large_pages *pages = &large->pages;
    BK_ASSERT(large->shown_count > 0);
    const uint32_t text_bytes = bk_large_window_start(large, large->shown_count);
    BK_ASSERT(start <= end);
    BK_ASSERT(end <= text_bytes);
    if (is_end) {
        const uint32_t last = large->shown[large->shown_count - 1U].index;
        return (window_side){.text_bytes = text_bytes - (uint32_t)end,
            .next = bk_large_pages_live_from(pages, last + 1U),
            .is_end = true};
    }
    return (window_side){.text_bytes = (uint32_t)start,
        .next = bk_large_pages_live_before(pages, large->shown[0].index)};
}

static blk_result window_enter(blk_large *large, const window_side *side) {
    BK_ASSERT(large->shown_count < large->shown_max);
    BK_ASSERT(side->next < large->pages.count);
    blk_piece text = {.text = NULL};
    blk_result result = bk_large_page_text(large, side->next, &text);
    if (result != BLK_OK) return result;
    const uint32_t at = side->is_end ? bk_large_window_start(large, large->shown_count) : 0;
    result = window_edit(large, at, at, text);
    if (result != BLK_OK) return result;
    const uint32_t slot = side->is_end ? large->shown_count : 0;
    bk_memory_move(&large->shown[slot + 1U], &large->shown[slot],
        (large->shown_count - slot) * sizeof(large->shown[0]));
    large->shown[slot] = (bk_large_shown){
        .index = side->next, .text_bytes = (uint32_t)text.text_bytes};
    large->shown_count += 1U;
    window_seen(large);
    return BLK_OK;
}

static blk_result window_leave(blk_large *large, bool is_end) {
    BK_ASSERT(large->shown_count > 1);
    const uint32_t slot = is_end ? large->shown_count - 1U : 0;
    const uint32_t start = bk_large_window_start(large, slot);
    const blk_piece nothing = {.text = NULL};
    const blk_result result = window_edit(
        large, start, start + large->shown[slot].text_bytes, nothing);
    if (result != BLK_OK) return result;
    large->shown_count -= 1U;
    bk_memory_move(&large->shown[slot], &large->shown[slot + 1U],
        (large->shown_count - slot) * sizeof(large->shown[0]));
    window_seen(large);
    return BLK_OK;
}

// Whether the page at the end of a side may leave, so that another one enters at the other side.
static bool window_may_leave(const blk_large *large, const window_side *side) {
    if (large->shown_count < 2) return false;
    const uint32_t slot = side->is_end ? large->shown_count - 1U : 0;
    const uint32_t text_bytes = large->shown[slot].text_bytes;
    if (text_bytes > side->text_bytes) return false; // The screen has some of it.
    if (text_bytes == 0 || large->shown_count == large->shown_max) return true;
    return side->text_bytes - text_bytes >= large->limits.window_bytes / 8U;
}

typedef struct window_step {
    blk_result result; // BLK_NOTHING_TO_DO if the window is good.
    bool is_needed;    // And not only to have it full.
    int64_t moved;
} window_step;

// One page enters or leaves.
static window_step window_step_once(blk_large *large, uint64_t start, uint64_t end) {
    const window_side before = window_side_of(large, start, end, false);
    const window_side after = window_side_of(large, start, end, true);
    const uint32_t window_bytes = large->limits.window_bytes;
    const uint32_t count = large->pages.count;
    const bool can_before = before.next < count;
    const bool can_after = after.next < count;
    window_step step = {.result = BLK_NOTHING_TO_DO};
    if (!can_before && !can_after) return step;
    const bool is_after = can_after && (!can_before || after.text_bytes <= before.text_bytes);
    const window_side *side = is_after ? &after : &before;
    const window_side *other = is_after ? &before : &after;
    step.is_needed = side->text_bytes < window_bytes / 8U;
    const uint32_t text_bytes = bk_large_window_start(large, large->shown_count);
    const uint32_t more = bk_large_pages_at(&large->pages, side->next)->bytes;
    const bool is_full = text_bytes + more > window_bytes || large->shown_count == large->shown_max;
    if (!is_full) {
        const uint32_t start_before = side->is_end ? 0 : text_bytes;
        step.result = window_enter(large, side);
        const uint32_t now = bk_large_window_start(large, large->shown_count);
        if (step.result == BLK_OK && !side->is_end) step.moved = (int64_t)now - start_before;
        return step;
    }
    if (!step.is_needed) return step;
    if (window_may_leave(large, other)) {
        const uint32_t leaves = large->shown[0].text_bytes;
        step.result = window_leave(large, other->is_end);
        if (step.result == BLK_OK && !other->is_end) step.moved = -(int64_t)leaves;
        return step;
    }
    // The screen has nearly all of the window: it is one very long line, or many rows. It may have
    // twice as much, as after an edit.
    if (text_bytes + more > 2U * window_bytes) return step;
    if (large->shown_count == large->shown_max) return step;
    step.result = window_enter(large, side);
    const uint32_t now = bk_large_window_start(large, large->shown_count);
    if (step.result == BLK_OK && !side->is_end) step.moved = (int64_t)now - text_bytes;
    return step;
}

blk_result bk_large_window_widen(blk_large *large, uint64_t start, uint64_t end, int64_t *moved) {
    BK_ASSERT(moved != NULL);
    BK_ASSERT(start <= end);
    *moved = 0;
    // Each step brings a page nearer, or takes out one that is far. The limit is never reached.
    for (uint32_t steps = 0; steps < 4U * large->shown_max; steps += 1) {
        const uint64_t start_now = (uint64_t)((int64_t)start + *moved);
        const uint64_t end_now = (uint64_t)((int64_t)end + *moved);
        const window_step step = window_step_once(large, start_now, end_now);
        if (step.result != BLK_OK) return steps == 0 ? step.result : BLK_OK;
        *moved += step.moved;
        if (!step.is_needed) return BLK_OK;
    }
    return BLK_OK;
}

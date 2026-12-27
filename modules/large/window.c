#include "large/window.h"

#include "base/assert.h"
#include "base/memory.h"
#include "blinky.h"
#include "blinky_large.h"
#include "large/count.h"
#include "large/pages.h"
#include "large/source.h"
#include "large/store.h"
#include "large/structs.h"

#include <stdbool.h>
#include <stddef.h>
#include <stdint.h>

// However few bytes each page has, as after most of a file is deleted, there is one screen of rows
// and some more at each side, if each page has a row.
#define SHOWN_USUAL 320U

uint32_t bk_large_shown_max(const bk_large_limits *limits) {
    BK_ASSERT(limits->page_bytes > 0);
    return SHOWN_USUAL + (4U * (limits->window_bytes / limits->page_bytes));
}

uint32_t bk_large_shown_room(const bk_large_limits *limits) {
    // A text is cut in pieces of a page, and an edit leaves twice the window at most.
    return bk_large_shown_max(limits) +
           (uint32_t)(bk_large_window_most(limits) / limits->page_bytes) + 1U;
}

uint64_t bk_large_window_most(const bk_large_limits *limits) {
    BK_ASSERT(limits->window_bytes > 0);
    return 2U * (uint64_t)limits->window_bytes;
}

uint64_t bk_large_document_bytes(const bk_large_limits *limits) {
    BK_ASSERT(limits->window_bytes >= limits->page_bytes);
    // An edit may leave twice the window, and all of it may be changed while the old text is still
    // held.
    return (4U * (uint64_t)limits->window_bytes) + (limits->window_bytes / 2U) +
           bk_large_text_max(limits->page_bytes) + limits->document_more;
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
    BK_ASSERT(large->shown_count <= large->shown_room);
    uint32_t slot = 0;
    while (slot < large->shown_count && large->shown[slot].index != index) slot += 1;
    return slot;
}

blk_piece bk_large_window_text(blk_large *large, uint32_t index) {
    const bk_large_page *page = bk_large_pages_at(&large->pages, index);
    const uint32_t slot = bk_large_window_find(large, index);
    const bool is_shown = slot < large->shown_count;
    const uint32_t bytes = is_shown ? large->shown[slot].text_bytes
                                    : bk_large_page_edited_bytes(page);
    BK_ASSERT(bytes <= bk_large_text_max(large->limits.page_bytes));
    if (!is_shown) {
        BK_ASSERT(bk_large_page_is(page, BK_LARGE_EDITED));
        bk_large_store_read(&large->store, (uint32_t)page->where, bytes, large->text);
    } else if (bytes > 0) {
        uint64_t copied = 0;
        const blk_result read = blk_text_read(blk_document_text(large->document),
            bk_large_window_start(large, slot), large->text, bytes, &copied);
        BK_ASSERT(read == BLK_OK);
        BK_ASSERT(copied == bytes);
    }
    return (blk_piece){.text = large->text, .text_bytes = bytes};
}

// Takes the snapshot again. What only the old one held is free in between, and that is when the
// document can make room for a command, and for some bytes more after it.
static blk_result window_renew(blk_large *large, const blk_command *command, uint64_t more_bytes) {
    if (large->before != NULL) blk_snapshot_release(large->before);
    const uint32_t more_edits = more_bytes > 0 ? 1U : 0U;
    const blk_result room = blk_document_edit_room(
        large->document, command, more_edits, more_bytes, NULL);
    // The place of the one that was released is free, and nobody else uses this document now.
    const blk_result taken = blk_snapshot_take(large->document, &large->before);
    BK_ASSERT(taken == BLK_OK);
    BK_ASSERT(large->before != NULL);
    return room;
}

static uint64_t window_version(const blk_large *large) {
    blk_document_info info = {.size = sizeof(info)};
    const blk_result known = blk_document_info_get(large->document, &info);
    BK_ASSERT(known == BLK_OK);
    return info.version;
}

void bk_large_window_seen(blk_large *large) {
    // The next edit is of the user, and it may write as much as what fits in the window.
    // No one undoes in this document, so what it has for that may go away.
    const blk_command nothing = {.size = sizeof(nothing), .flags = BLK_COMMAND_FORGETS};
    const uint64_t most = bk_large_window_most(&large->limits);
    large->has_room = window_renew(large, &nothing, most) == BLK_OK;
    large->version = window_version(large);
}

bool bk_large_window_is_seen(const blk_large *large) {
    BK_ASSERT(large->before != NULL);
    return window_version(large) == large->version;
}

blk_result bk_large_window_command(blk_large *large, const blk_command *command) {
    BK_ASSERT(command->count > 0);
    const blk_result result = blk_document_edit(large->document, command, NULL);
    if (result != BLK_SNAPSHOT_HOLDS_MEMORY) return result;
    // What changed after the snapshot is only known with it.
    if (!bk_large_window_is_seen(large)) return result;
    const blk_result room = window_renew(large, command, 0);
    return room == BLK_OK ? blk_document_edit(large->document, command, NULL) : room;
}

blk_result bk_large_window_edit(blk_large *large, uint32_t start, uint32_t end, blk_piece text) {
    const blk_edit edit = {
        .start = start, .end = end, .text = text.text, .text_bytes = text.text_bytes};
    const blk_command command = {
        .size = sizeof(command), .flags = BLK_COMMAND_FORGETS, .edits = &edit, .count = 1};
    BK_ASSERT(start <= end);
    return bk_large_window_command(large, &command);
}

// The page that enters is not in the room of edited text any more, and then the one that leaves
// goes there. It has the place that it left free when it entered, and more if it grew.
static void window_entered(blk_large *large, uint32_t index) {
    bk_large_page page = *bk_large_pages_at(&large->pages, index);
    if (!bk_large_page_is(&page, BK_LARGE_EDITED)) return;
    BK_ASSERT(page.where != BK_LARGE_NOWHERE);
    bk_large_store_free(&large->store, (uint32_t)page.where);
    page.where = BK_LARGE_NOWHERE;
    bk_large_pages_set(&large->pages, index, &page);
}

// Its text is still in the snapshot, where it was before the edit that took it out.
static void window_left(blk_large *large, const bk_large_shown *shown, uint32_t start) {
    bk_large_page page = *bk_large_pages_at(&large->pages, shown->index);
    if (!bk_large_page_is(&page, BK_LARGE_EDITED)) return;
    BK_ASSERT(page.where == BK_LARGE_NOWHERE);
    BK_ASSERT(bk_large_page_edited_bytes(&page) == shown->text_bytes);
    page.where = bk_large_store_write(
        &large->store, blk_snapshot_text(large->before), start, shown->text_bytes);
    bk_large_pages_set(&large->pages, shown->index, &page);
}

static void window_all_left(blk_large *large) {
    uint32_t start = 0;
    for (uint32_t slot = 0; slot < large->shown_count; slot += 1) {
        window_left(large, &large->shown[slot], start);
        start += large->shown[slot].text_bytes;
    }
}

blk_result bk_large_window_empty(blk_large *large) {
    const blk_piece nothing = {.text = NULL};
    const uint32_t end = (uint32_t)blk_text_end(blk_document_text(large->document)).byte;
    const blk_result result = end == 0 ? BLK_OK : bk_large_window_edit(large, 0, end, nothing);
    if (result != BLK_OK) return result;
    window_all_left(large);
    large->shown_count = 0;
    bk_large_window_seen(large);
    return BLK_OK;
}

blk_result bk_large_window_show(blk_large *large, uint32_t index) {
    if (bk_large_window_find(large, index) < large->shown_count) return BLK_OK;
    blk_piece text = {.text = NULL};
    blk_result result = bk_large_page_text(large, index, &text);
    if (result != BLK_OK) return result;
    result = bk_large_window_edit(large, 0, bk_large_window_start(large, large->shown_count), text);
    if (result != BLK_OK) return result;
    window_entered(large, index);
    window_all_left(large);
    large->shown[0] = (bk_large_shown){.index = index, .text_bytes = (uint32_t)text.text_bytes};
    large->shown_count = 1;
    bk_large_window_seen(large);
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
    BK_ASSERT(large->shown_count < large->shown_room);
    BK_ASSERT(side->next < large->pages.count);
    blk_piece text = {.text = NULL};
    blk_result result = bk_large_page_text(large, side->next, &text);
    if (result != BLK_OK) return result;
    const uint32_t at = side->is_end ? bk_large_window_start(large, large->shown_count) : 0;
    result = bk_large_window_edit(large, at, at, text);
    if (result != BLK_OK) return result;
    window_entered(large, side->next);
    const uint32_t slot = side->is_end ? large->shown_count : 0;
    bk_memory_move(&large->shown[slot + 1U], &large->shown[slot],
        (large->shown_count - slot) * sizeof(large->shown[0]));
    large->shown[slot] = (bk_large_shown){
        .index = side->next, .text_bytes = (uint32_t)text.text_bytes};
    large->shown_count += 1U;
    bk_large_window_seen(large);
    return BLK_OK;
}

static blk_result window_leave(blk_large *large, bool is_end) {
    BK_ASSERT(large->shown_count > 1);
    const uint32_t slot = is_end ? large->shown_count - 1U : 0;
    const uint32_t start = bk_large_window_start(large, slot);
    const blk_piece nothing = {.text = NULL};
    const blk_result result = bk_large_window_edit(
        large, start, start + large->shown[slot].text_bytes, nothing);
    if (result != BLK_OK) return result;
    window_left(large, &large->shown[slot], start);
    large->shown_count -= 1U;
    bk_memory_move(&large->shown[slot], &large->shown[slot + 1U],
        (large->shown_count - slot) * sizeof(large->shown[0]));
    bk_large_window_seen(large);
    return BLK_OK;
}

blk_result bk_large_window_only(blk_large *large, uint32_t first, uint32_t last) {
    blk_result result = BLK_OK;
    BK_ASSERT(bk_large_window_find(large, first) < large->shown_count);
    while (result == BLK_OK && large->shown[0].index < first) result = window_leave(large, false);
    while (result == BLK_OK && large->shown[large->shown_count - 1U].index > last) {
        result = window_leave(large, true);
    }
    return result;
}

blk_result bk_large_window_again(blk_large *large, uint32_t first, uint32_t last) {
    BK_ASSERT(first <= last);
    blk_result result = BLK_OK;
    if (large->shown_count == 0) result = bk_large_window_show(large, first);
    BK_ASSERT(result != BLK_OK || large->shown[0].index == first);
    while (result == BLK_OK) {
        const uint32_t end = bk_large_window_start(large, large->shown_count);
        const window_side side = window_side_of(large, end, end, true);
        if (side.next > last) return BLK_OK;
        result = window_enter(large, &side);
    }
    return result;
}

static bool window_is_long(const blk_large *large) {
    BK_ASSERT(large->shown_count <= large->shown_room);
    if (large->shown_count > large->shown_max) return true;
    return bk_large_window_start(large, large->shown_count) > bk_large_window_most(&large->limits);
}

void bk_large_window_trim(blk_large *large, uint32_t first, uint32_t last, bool may_move) {
    BK_ASSERT(first <= last);
    while (large->shown_count > 1 && window_is_long(large)) {
        const bool is_after = large->shown[large->shown_count - 1U].index > last;
        if (!is_after && (!may_move || large->shown[0].index >= first)) return;
        if (window_leave(large, is_after) != BLK_OK) return;
    }
}

// A page without text enters between the others, if it goes there, and the document does not
// change. False if it goes somewhere else.
static bool window_enter_empty(blk_large *large, uint32_t index) {
    const uint32_t count = large->shown_count;
    if (bk_large_window_find(large, index) < count) return true;
    if (count == 0 || count >= large->shown_max) return false;
    if (index < large->shown[0].index) return false;
    uint32_t slot = 0;
    while (slot < count && large->shown[slot].index < index) slot += 1;
    const uint32_t last = large->shown[slot - 1U].index;
    if (slot == count && bk_large_pages_live_from(&large->pages, last + 1U) < index) return false;
    bk_memory_move(&large->shown[slot + 1U], &large->shown[slot],
        (uint64_t)(count - slot) * sizeof(large->shown[0]));
    window_entered(large, index);
    large->shown[slot] = (bk_large_shown){.index = index};
    large->shown_count += 1U;
    return true;
}

// The pages without text go out, but not the one of `keep`, and one stays at least.
static void window_purge(blk_large *large, uint32_t keep) {
    BK_ASSERT(large->shown_count > 0);
    uint32_t kept = 0;
    for (uint32_t slot = 0; slot < large->shown_count; slot += 1) {
        const bk_large_shown shown = large->shown[slot];
        const bool is_last_one = kept == 0 && slot + 1U == large->shown_count;
        if (shown.text_bytes == 0 && shown.index != keep && !is_last_one) {
            window_left(large, &shown, 0);
            continue;
        }
        large->shown[kept] = shown;
        kept += 1U;
    }
    large->shown_count = kept;
}

void bk_large_window_purge(blk_large *large) {
    window_purge(large, UINT32_MAX);
}

// The page after the ones that are shown.
static blk_result window_reach_one(blk_large *large, uint32_t index) {
    if (bk_large_window_find(large, index) < large->shown_count) return BLK_OK;
    if (large->shown_count >= large->shown_max) return BLK_LIMIT_REACHED;
    if (bk_large_pages_at(&large->pages, index)->bytes == 0) {
        const bool is_there = window_enter_empty(large, index);
        BK_ASSERT(is_there);
        return BLK_OK;
    }
    const uint32_t end = bk_large_window_start(large, large->shown_count);
    const window_side side = window_side_of(large, end, end, true);
    BK_ASSERT(side.next == index);
    return window_enter(large, &side);
}

blk_result bk_large_window_reach(
    blk_large *large, uint32_t first, uint32_t last, uint32_t more_bytes) {
    BK_ASSERT(first <= last);
    BK_ASSERT(last < large->pages.count);
    const bool is_empty = bk_large_pages_at(&large->pages, first)->bytes == 0;
    blk_result result = BLK_OK;
    if (!is_empty || !window_enter_empty(large, first)) result = bk_large_window_show(large, first);
    if (result != BLK_OK) return result;
    const uint64_t text_bytes = bk_large_window_start(large, large->shown_count);
    const bool has_room = text_bytes + more_bytes <= bk_large_window_most(&large->limits);
    const bool is_there = bk_large_window_find(large, last) < large->shown_count;
    // With the others there might be no room for all of these. The ones that are read stay, so an
    // app that has to call again for each page that it reads gets there.
    if (!has_room || !is_there) result = bk_large_window_only(large, first, last);
    if (!is_there) window_purge(large, first);
    for (uint32_t index = first + 1U; result == BLK_OK && index <= last; index += 1) {
        const bk_large_page *page = bk_large_pages_at(&large->pages, index);
        if (bk_large_page_is(page, BK_LARGE_GONE)) continue;
        // There may be more empty ones in a row than what the window has, and nothing is edited in
        // the ones of the middle.
        if (page->bytes == 0 && index < last) continue;
        result = window_reach_one(large, index);
    }
    return result;
}

// Whether the page at the end of a side may leave, so that another one enters at the other side.
static bool window_may_leave(
    const blk_large *large, const window_side *side, uint32_t other_bytes) {
    if (large->shown_count < 2) return false;
    const uint32_t slot = side->is_end ? large->shown_count - 1U : 0;
    const uint32_t text_bytes = large->shown[slot].text_bytes;
    if (text_bytes > side->text_bytes) return false; // The screen has some of it.
    if (text_bytes == 0) return true;
    // With as many pages as there may be, all of them short, the shorter side gets longer.
    if (large->shown_count >= large->shown_max) {
        return side->text_bytes - text_bytes >= other_bytes;
    }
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
    const bool is_full = text_bytes + more > window_bytes || large->shown_count >= large->shown_max;
    if (!is_full) {
        const uint32_t start_before = side->is_end ? 0 : text_bytes;
        step.result = window_enter(large, side);
        const uint32_t now = bk_large_window_start(large, large->shown_count);
        if (step.result == BLK_OK && !side->is_end) step.moved = (int64_t)now - start_before;
        return step;
    }
    if (!step.is_needed) return step;
    if (window_may_leave(large, other, side->text_bytes)) {
        const uint32_t leaves = large->shown[0].text_bytes;
        step.result = window_leave(large, other->is_end);
        if (step.result == BLK_OK && !other->is_end) step.moved = -(int64_t)leaves;
        return step;
    }
    // The screen has nearly all of the window: it is one very long line, or many rows. It may have
    // twice as much, as after an edit.
    if (text_bytes + more > bk_large_window_most(&large->limits)) return step;
    if (large->shown_count >= large->shown_max) return step;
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

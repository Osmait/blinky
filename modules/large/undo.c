#include "large/undo.h"

#include "base/assert.h"
#include "base/pieces.h"
#include "blinky.h"
#include "blinky_large.h"
#include "large/count.h"
#include "large/follow.h"
#include "large/gone.h"
#include "large/history.h"
#include "large/pages.h"
#include "large/source.h"
#include "large/store.h"
#include "large/structs.h"
#include "large/window.h"

#include <stdbool.h>
#include <stddef.h>
#include <stdint.h>

// How much one call does. A step may have a change in each page of the file.
#define UNDO_RECORDS_MAX 4096U
#define UNDO_MOVES_MAX 64U

// The pages that a step took out whole cannot come back, so their text is of no use.
static void undo_release(blk_large *large, const bk_large_record *record) {
    if ((record->flags & BK_LARGE_RECORD_GONE) == 0) return;
    BK_ASSERT(record->number <= record->at);
    uint32_t index = bk_large_pages_from(&large->pages, record->number);
    while (index < large->pages.count) {
        bk_large_page page = *bk_large_pages_at(&large->pages, index);
        if (bk_large_page_number(&page) > record->at) break;
        const uint32_t both = BK_LARGE_GONE | BK_LARGE_EDITED;
        if ((bk_large_page_flags(&page) & both) == both) {
            bk_large_store_free(&large->store, (uint32_t)page.where);
            page.where = BK_LARGE_BLOCK_NONE;
            page.bytes = 0;
            page.breaks = 0;
            bk_large_pages_set(&large->pages, index, &page);
        }
        index += 1;
    }
}

bool bk_large_undo_drop(blk_large *large) {
    const bk_large_history old = large->history;
    if (!bk_large_history_drop(&large->history)) return false;
    const uint32_t dropped = old.count - large->history.count;
    BK_ASSERT(dropped > 0);
    for (uint32_t index = 0; index < dropped; index += 1) {
        undo_release(large, bk_large_history_at(&old, index));
    }
    return true;
}

void bk_large_undo_clear(blk_large *large) {
    BK_ASSERT(large->history.done <= large->history.count);
    for (uint32_t index = 0; index < large->history.count; index += 1) {
        undo_release(large, bk_large_history_at(&large->history, index));
    }
    bk_large_history_clear(&large->history);
}

// Whether a record changes a page with that number, or takes it away.
static bool undo_is_of(const bk_large_record *record, uint32_t number) {
    const bool is_gone = (record->flags & BK_LARGE_RECORD_GONE) != 0;
    const uint32_t last = is_gone ? record->at : record->number;
    BK_ASSERT(record->number <= last);
    return record->number <= number && number <= last;
}

bool bk_large_undo_takes(const blk_large *large, uint32_t number) {
    const bk_large_history *history = &large->history;
    BK_ASSERT(history->done <= history->count);
    for (uint32_t index = history->done; index < history->count; index += 1) {
        const bk_large_record *record = bk_large_history_at(history, index);
        const bool is_gone = (record->flags & BK_LARGE_RECORD_GONE) != 0;
        if (is_gone && undo_is_of(record, number)) return true;
    }
    return false;
}

uint32_t bk_large_undo_pages(const blk_large *large, bool has_redo) {
    const bk_large_history *history = &large->history;
    BK_ASSERT(history->done <= history->count);
    const uint32_t count = has_redo ? history->count : history->done;
    uint32_t end = 0;
    for (uint32_t index = 0; index < count; index += 1) {
        const bk_large_record *record = bk_large_history_at(history, index);
        const bool is_gone = (record->flags & BK_LARGE_RECORD_GONE) != 0;
        const uint32_t last = is_gone ? record->at : record->number;
        if (last >= end) end = last + 1U;
    }
    return end;
}

void bk_large_undo_forget_gone(blk_large *large) {
    const bk_large_history *history = &large->history;
    BK_ASSERT(history->done <= history->count);
    uint32_t left = history->done;
    while (left > 0 && (bk_large_history_at(history, left - 1U)->flags & BK_LARGE_RECORD_GONE) == 0)
        left -= 1U;
    // The steps up to the last one that would bring back pages that are gone.
    while (left > 0) {
        const uint32_t count = history->count;
        if (!bk_large_undo_drop(large)) bk_large_undo_clear(large);
        const uint32_t dropped = count - history->count;
        BK_ASSERT(dropped > 0);
        left -= dropped < left ? dropped : left;
    }
}

// Where the text of a record is now: its first page, what is before it there, and its last page.
typedef struct undo_where {
    uint32_t first;
    uint32_t last;
    uint32_t at;
} undo_where;

// Whether it is known how long the text of a page is, and not only that it is no longer.
static bool undo_is_sure(const bk_large_page *page) {
    return page->bytes == 0 || bk_large_page_is(page, BK_LARGE_KNOWN);
}

static undo_where undo_find(const blk_large *large, uint32_t number, uint32_t at, uint32_t bytes) {
    const bk_large_pages *pages = &large->pages;
    uint32_t index = bk_large_pages_numbered(pages, number);
    uint32_t left = at;
    uint32_t text_bytes = bk_large_page_edited_bytes(bk_large_pages_at(pages, index));
    while (left > text_bytes) {
        BK_ASSERT(undo_is_sure(bk_large_pages_at(pages, index)));
        left -= text_bytes;
        index += 1;
        text_bytes = bk_large_page_edited_bytes(bk_large_pages_at(pages, index));
    }
    undo_where where = {.first = index, .last = index, .at = left};
    uint64_t end = (uint64_t)left + bytes;
    while (end > text_bytes) {
        end -= text_bytes;
        where.last += 1U;
        text_bytes = bk_large_page_edited_bytes(bk_large_pages_at(pages, where.last));
    }
    BK_ASSERT(bk_large_page_number(bk_large_pages_at(pages, where.last)) == number);
    return where;
}

// The pages that went away whole come back, or go away again.
static blk_result undo_gone(
    blk_large *large, const bk_large_record *record, bool is_redo, bk_large_undone *undone) {
    const bk_large_pages *pages = &large->pages;
    const uint32_t first = bk_large_pages_from(pages, record->number);
    const uint32_t end = record->at + 1U == BK_LARGE_NUMBERS_MAX
                             ? pages->count
                             : bk_large_pages_from(pages, record->at + 1U);
    BK_ASSERT(first < end);
    *undone = (bk_large_undone){.start = 0};
    if (!is_redo) return bk_large_gone_unset(large, first, end - 1U);
    // If the file grew in between, how the first one starts may not be known any more.
    if (!bk_large_page_is(bk_large_pages_at(pages, first), BK_LARGE_KNOWN)) {
        blk_piece raw = {.text = NULL};
        const blk_result read = bk_large_page_read(large, first, &raw);
        if (read != BLK_OK) return read;
    }
    const blk_result result = bk_large_gone_set(large, first, end - 1U);
    if (result != BLK_OK) return result;
    if (large->shown[0].index < first) undone->start = large->shown[0].text_bytes;
    undone->end = undone->start;
    return BLK_OK;
}

static blk_result undo_one(
    blk_large *large, const bk_large_record *record, bool is_redo, bk_large_undone *undone) {
    if ((record->flags & BK_LARGE_RECORD_GONE) != 0) {
        return undo_gone(large, record, is_redo, undone);
    }
    const uint32_t taken = is_redo ? record->old_bytes : record->new_bytes;
    const uint32_t given = is_redo ? record->new_bytes : record->old_bytes;
    const uint32_t text_at = record->text_at + (is_redo ? record->old_bytes : 0U);
    const undo_where where = undo_find(large, record->number, record->at, taken);
    const blk_result shown = bk_large_window_reach(large, where.first, where.last, given);
    if (shown != BLK_OK) return shown;
    const uint32_t slot = bk_large_window_find(large, where.first);
    const uint32_t place = bk_large_window_start(large, slot) + where.at;
    const blk_piece text = {.text = &large->history.text[text_at], .text_bytes = given};
    const blk_result result = bk_large_window_edit(large, place, place + taken, text);
    if (result != BLK_OK) return result;
    const bk_piece piece = {
        .start_old = place,
        .end_old = place + taken,
        .start_new = place,
        .end_new = place + given,
    };
    undone->start = place;
    undone->end = (uint64_t)place + given;
    const bool had_pairs = (record->flags & BK_LARGE_RECORD_PAIRS) != 0;
    return bk_large_follow_piece(large, slot, &piece,
        BK_LARGE_FOLLOW_IS_UNDO | (had_pairs ? BK_LARGE_FOLLOW_HAD_PAIRS : 0U));
}

// Whether a step ends after so many records.
static bool undo_is_over(const bk_large_history *history) {
    if (history->done == history->count) return true;
    const bk_large_record *next = bk_large_history_at(history, history->done);
    return (next->flags & BK_LARGE_RECORD_STARTS) != 0;
}

blk_result bk_large_undo(blk_large *large, bool is_redo, bk_large_undone *undone) {
    bk_large_history *history = &large->history;
    BK_ASSERT(undone != NULL);
    BK_ASSERT(history->done <= history->count);
    *undone = (bk_large_undone){.start = 0};
    if (history->done == (is_redo ? history->count : 0U)) return BLK_NOTHING_TO_DO;
    uint32_t moves = 0;
    for (uint32_t records = 0; records < UNDO_RECORDS_MAX; records += 1) {
        const bk_large_record record = *bk_large_history_at(
            history, is_redo ? history->done : history->done - 1U);
        const uint32_t shown = large->shown_count == 0 ? 0 : large->shown[0].index;
        const blk_result result = undo_one(large, &record, is_redo, undone);
        if (result != BLK_OK) return result;
        history->done = is_redo ? history->done + 1U : history->done - 1U;
        if (undo_is_over(history)) return BLK_OK;
        moves += large->shown[0].index == shown ? 0U : 1U;
        if (moves == UNDO_MOVES_MAX) break;
    }
    undone->is_more = true;
    return BLK_OK;
}

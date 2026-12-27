#include "large/erase.h"

#include "base/assert.h"
#include "blinky.h"
#include "blinky_large.h"
#include "large/count.h"
#include "large/follow.h"
#include "large/gone.h"
#include "large/history.h"
#include "large/pages.h"
#include "large/places.h"
#include "large/source.h"
#include "large/structs.h"
#include "large/undo.h"
#include "large/window.h"

#include <stdbool.h>
#include <stddef.h>
#include <stdint.h>

// A page of the table, and which bytes it has.
typedef struct erase_page {
    uint32_t index;
    uint64_t start;
    uint64_t end;
    bool is_invalid; // It cannot be edited, but it can go away whole.
} erase_page;

static blk_result erase_know(blk_large *large, uint32_t index) {
    if (bk_large_page_is(bk_large_pages_at(&large->pages, index), BK_LARGE_KNOWN)) return BLK_OK;
    blk_piece raw = {.text = NULL};
    return bk_large_page_read(large, index, &raw);
}

static blk_result erase_find(blk_large *large, uint64_t byte, erase_page *found) {
    // Reading a page may move where it starts, by some bytes, and then the byte is of another one.
    for (uint32_t tries = 0; tries < 4; tries += 1) {
        uint64_t start = 0;
        const uint32_t index = bk_large_pages_find(&large->pages, byte, &start);
        const blk_result result = erase_know(large, index);
        if (result != BLK_OK) return result;
        if (bk_large_pages_find(&large->pages, byte, &start) != index) continue;
        const bk_large_page *page = bk_large_pages_at(&large->pages, index);
        *found = (erase_page){.index = index,
            .start = start,
            .end = start + page->bytes,
            .is_invalid = bk_large_page_is(page, BK_LARGE_INVALID) &&
                          !bk_large_page_is(page, BK_LARGE_EDITED)};
        return BLK_OK;
    }
    BK_ASSERT(false);
    return BLK_INVALID;
}

// `end` is where the part that is done started. If the rest is nothing, both are the same.
static void erase_done(bk_large_erased *erased, uint64_t start, uint64_t end) {
    BK_ASSERT(start <= end || erased->start >= start);
    const bool is_over = erased->start >= start;
    erased->end = end;
    if (is_over) erased->start = end;
}

// Text --------------------------------------------------------------------------------------------

// Where a part starts, so that it fits in a step of undo that has nothing else. A longer one could
// not go on after saving either.
static uint32_t erase_cut(const blk_large *large, uint32_t start, uint32_t end) {
    const uint32_t most = (large->limits.undo_text_max / 2U) - 1U;
    BK_ASSERT(start < end);
    if (end - start <= most) return start;
    const blk_text *text = blk_document_text(large->document);
    uint32_t cut = end - most;
    blk_place letter = {.byte = 0};
    while (blk_text_place(text, cut, &letter) != BLK_OK) cut += 1U;
    BK_ASSERT(cut < end);
    return cut;
}

static blk_result erase_text(blk_large *large, const erase_page *page, bk_large_erased *erased) {
    if (page->is_invalid) return BLK_LARGE_NOT_UTF8;
    blk_result result = bk_large_window_show(large, page->index);
    if (result != BLK_OK) return result;
    const bk_large_placed placed = bk_large_placed_of(
        large, bk_large_window_find(large, page->index));
    uint32_t from = 0;
    uint32_t to = placed.text_bytes;
    if (erased->start > page->start) {
        const uint32_t raw_at = (uint32_t)(erased->start - page->start);
        result = bk_large_place_text(large, &placed, raw_at, &from);
        if (result != BLK_OK) return result;
    }
    if (erased->end < page->end) {
        const uint32_t raw_at = (uint32_t)(erased->end - page->start);
        result = bk_large_place_text(large, &placed, raw_at, &to);
        if (result != BLK_OK) return result;
    }
    if (from >= to) {
        // Both are inside of the same letter.
        const uint64_t start = erased->start > page->start ? erased->start : page->start;
        erase_done(erased, page->start, start);
        return BLK_OK;
    }
    const uint32_t first = placed.start + from;
    from = erase_cut(large, first, placed.start + to) - placed.start;
    const blk_piece nothing = {.text = NULL};
    result = bk_large_window_edit(large, placed.start + from, placed.start + to, nothing);
    if (result != BLK_OK) return result;
    result = bk_large_follow(
        large, BK_LARGE_FOLLOW_KEEPS_UNDO | (erased->has_changed ? BK_LARGE_FOLLOW_CONTINUES : 0U));
    if (result != BLK_OK) return result;
    erased->has_changed = true;
    const uint64_t end = bk_large_place_end_byte(large, placed.start + from);
    if (placed.start + from == first) {
        erase_done(erased, page->start, end);
        return BLK_OK;
    }
    // There is more in this page, and its lines may be as long as others now, that it is edited.
    if (erased->start > page->start) erased->start = bk_large_place_end_byte(large, first);
    erase_done(erased, end, end);
    return BLK_OK;
}

// Whole pages -------------------------------------------------------------------------------------

typedef struct erase_run {
    uint32_t first;
    uint32_t last;
} erase_run;

// The pages with the number of one, if all of them are to be deleted. Undo knows the pages by their
// number, so the ones that were one page go together.
static bool erase_group(
    const blk_large *large, const erase_page *page, const bk_large_erased *erased, erase_run *run) {
    const bk_large_pages *pages = &large->pages;
    if (erased->end < page->end) return false;
    const uint32_t number = bk_large_page_number(bk_large_pages_at(pages, page->index));
    run->first = bk_large_pages_from(pages, number);
    run->last = page->index;
    while (run->last + 1U < pages->count) {
        const bk_large_page *next = bk_large_pages_at(pages, run->last + 1U);
        if (bk_large_page_number(next) != number) break;
        if (next->bytes > 0) return false;
        run->last += 1U;
    }
    return bk_large_pages_before(pages, run->first).bytes >= erased->start;
}

// And all of the ones before them that are deleted too, up to one that is gone already.
static void erase_run_widen(const blk_large *large, uint64_t start, erase_run *run) {
    const bk_large_pages *pages = &large->pages;
    uint64_t byte = bk_large_pages_before(pages, run->first).bytes;
    uint32_t index = run->first;
    BK_ASSERT(byte >= start);
    while (index > 0) {
        const bk_large_page *page = bk_large_pages_at(pages, index - 1U);
        if (bk_large_page_is(page, BK_LARGE_GONE) || byte - start < page->bytes) return;
        byte -= page->bytes;
        index -= 1;
        const bool is_first = index == 0 || bk_large_page_number(bk_large_pages_at(
                                                pages, index - 1U)) != bk_large_page_number(page);
        if (is_first) run->first = index;
    }
}

static blk_result erase_pages(blk_large *large, const erase_run *run, bk_large_erased *erased) {
    bk_large_history *history = &large->history;
    bool goes_on = erased->has_changed;
    if (!bk_large_history_takes(history, 1, 0, &goes_on)) return BLK_LIMIT_REACHED;
    // How it starts says whether the page before it has to keep its last line break.
    blk_result result = erase_know(large, run->first);
    if (result != BLK_OK) return result;
    const uint64_t start = bk_large_pages_before(&large->pages, run->first).bytes;
    result = bk_large_gone_set(large, run->first, run->last);
    if (result != BLK_OK) return result;
    const bk_large_record record = {
        .number = bk_large_page_number(bk_large_pages_at(&large->pages, run->first)),
        .at = bk_large_page_number(bk_large_pages_at(&large->pages, run->last)),
        .flags = BK_LARGE_RECORD_GONE | (goes_on ? 0U : BK_LARGE_RECORD_STARTS),
    };
    uint8_t *text = NULL;
    bk_large_history_cut(history);
    while (!bk_large_history_add(history, &record, &text)) {
        // One step may have all the records, and then this is another one: a step that goes on was
        // looked at before.
        if (bk_large_undo_drop(large)) continue;
        BK_ASSERT(!goes_on);
        bk_large_undo_clear(large);
    }
    erased->has_changed = true;
    erase_done(erased, start, bk_large_pages_before(&large->pages, run->first).bytes);
    return BLK_OK;
}

// All together ------------------------------------------------------------------------------------

// Whether the pages with the number of one can be deleted: all of them together, or each one as
// text.
static blk_result erase_check_group(
    blk_large *large, const erase_page *page, const bk_large_erased *erased) {
    const bk_large_pages *pages = &large->pages;
    const uint32_t number = bk_large_page_number(bk_large_pages_at(pages, page->index));
    uint32_t index = bk_large_pages_from(pages, number);
    uint64_t start = bk_large_pages_before(pages, index).bytes;
    const uint64_t group = start;
    bool has_invalid = false;
    while (index < pages->count) {
        if (bk_large_page_number(bk_large_pages_at(pages, index)) != number) break;
        if (bk_large_page_is(bk_large_pages_at(pages, index), BK_LARGE_GONE)) return BLK_OK;
        const blk_result result = erase_know(large, index);
        if (result != BLK_OK) return result;
        const bk_large_page *own = bk_large_pages_at(pages, index);
        const bool is_here = start < erased->end && start + own->bytes > erased->start;
        const bool is_edited = bk_large_page_is(own, BK_LARGE_EDITED);
        if (is_here && !is_edited && bk_large_page_is(own, BK_LARGE_INVALID)) has_invalid = true;
        start += own->bytes;
        index += 1;
    }
    const bool is_whole = erased->start <= group && erased->end >= start;
    return has_invalid && !is_whole ? BLK_LARGE_NOT_UTF8 : BLK_OK;
}

// Before anything is done, both ends have to be where something can be edited.
static blk_result erase_check(blk_large *large, const bk_large_erased *erased) {
    erase_page page;
    blk_result result = erase_find(large, erased->start, &page);
    if (result == BLK_OK) result = erase_check_group(large, &page, erased);
    if (result == BLK_OK) result = erase_find(large, erased->end - 1U, &page);
    return result == BLK_OK ? erase_check_group(large, &page, erased) : result;
}

blk_result bk_large_erase(blk_large *large, bk_large_erased *erased) {
    BK_ASSERT(erased != NULL);
    if (erased->start >= erased->end) return BLK_NOTHING_TO_DO;
    if (!erased->has_changed) {
        const blk_result result = erase_check(large, erased);
        if (result != BLK_OK) return result;
    }
    erase_page page;
    const blk_result result = erase_find(large, erased->end - 1U, &page);
    if (result != BLK_OK) return result;
    // What is short goes as text, as undo has it after saving too.
    const bool is_long = erased->end - erased->start > large->limits.window_bytes;
    erase_run run = {.first = 0};
    if ((is_long || page.is_invalid) && erase_group(large, &page, erased, &run)) {
        if (is_long) erase_run_widen(large, erased->start, &run);
        return erase_pages(large, &run, erased);
    }
    return erase_text(large, &page, erased);
}

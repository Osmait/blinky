#include "large/find.h"

#include "base/assert.h"
#include "base/memory.h"
#include "blinky.h"
#include "blinky_large.h"
#include "large/count.h"
#include "large/follow.h"
#include "large/history.h"
#include "large/pages.h"
#include "large/parts.h"
#include "large/places.h"
#include "large/structs.h"
#include "large/window.h"

#include <stdbool.h>
#include <stddef.h>
#include <stdint.h>

#define LETTER_BYTES_MAX 4U
#define WORK_BYTES (1U << 20U)
#define BACK_BYTES 4096U

// The core ----------------------------------------------------------------------------------------

static uint32_t find_match_max(const bk_large_wanted *wanted) {
    BK_ASSERT(wanted->pattern_bytes > 0);
    BK_ASSERT(wanted->pattern_bytes <= BK_LARGE_PATTERN_MAX);
    return wanted->ignores_case ? 3U * wanted->pattern_bytes : wanted->pattern_bytes;
}

static blk_result find_open(const blk_large_find *find, const bk_large_wanted *wanted,
    const blk_match *range, blk_search *search) {
    const blk_search_options options = {
        .size = sizeof(options),
        .flags = wanted->ignores_case ? BLK_SEARCH_IGNORES_CASE : 0U,
        .pattern = wanted->pattern,
        .pattern_bytes = wanted->pattern_bytes,
        .separators = wanted->separators,
        .separators_bytes = wanted->separators_bytes,
        .start = range->start,
        .end = range->end,
    };
    return blk_search_open(blk_document_text(find->document), &options, search);
}

static bool find_go(blk_search *search, blk_match *match) {
    uint32_t state = BLK_SEARCH_MORE;
    BK_ASSERT(match != NULL);
    while (state == BLK_SEARCH_MORE) state = blk_search_next(search, WORK_BYTES, match);
    return state == BLK_SEARCH_FOUND;
}

blk_result bk_large_wanted_check(const blk_large_find *find, const bk_large_wanted *wanted) {
    BK_ASSERT(find->document != NULL);
    BK_ASSERT(wanted->pattern != NULL || wanted->pattern_bytes == 0);
    if (wanted->pattern_bytes > BK_LARGE_PATTERN_MAX) return BLK_LIMIT_REACHED;
    const blk_match nothing = {.start = 0};
    blk_search search;
    return find_open(find, wanted, &nothing, &search);
}

// The page that is looked at ----------------------------------------------------------------------

typedef struct find_page {
    bk_large_placed placed;
    uint64_t byte;  // Where it starts in the file.
    uint32_t end;   // Of its text.
    uint32_t at;    // The place that was asked for.
    uint32_t reach; // Where a match that starts in it may end.
} find_page;

// The page of a byte, with what it needs around it.
static blk_result find_page_show(
    blk_large_find *find, const bk_large_wanted *wanted, uint64_t byte, find_page *page) {
    blk_large *large = find->large;
    const uint32_t match_max = find_match_max(wanted);
    // Reading a page may move where it starts, by some bytes, and then the byte is of another one.
    for (uint32_t tries = 0; tries < 4; tries += 1) {
        uint64_t start = 0;
        const uint32_t index = bk_large_pages_find(&large->pages, byte, &start);
        const blk_result result = bk_large_parts_show(find, index, match_max + LETTER_BYTES_MAX);
        if (result != BLK_OK) return result;
        if (bk_large_pages_find(&large->pages, byte, &start) != index) continue;
        const uint32_t slot = bk_large_parts_find(find, index);
        BK_ASSERT(slot < find->count);
        *page = (find_page){.placed = bk_large_parts_at(find, slot), .byte = start};
        page->end = page->placed.start + page->placed.text_bytes;
        const uint32_t all = bk_large_parts_bytes(find);
        const uint32_t reach = page->end + match_max - 1U;
        page->reach = reach >= all ? all
                                   : (uint32_t)bk_large_place_letter(page->placed.text, reach).byte;
        return BLK_OK;
    }
    BK_ASSERT(false);
    return BLK_INVALID;
}

// Where a place is in the file, as the end of something: it is of the page that it ends, if it is
// between two.
static blk_result find_end_byte(blk_large_find *find, uint32_t place, uint64_t *byte) {
    uint32_t slot = 0;
    bk_large_placed placed = bk_large_parts_at(find, slot);
    while (place - placed.start > placed.text_bytes) {
        slot += 1;
        placed = bk_large_parts_at(find, slot);
    }
    uint32_t raw_at = 0;
    const blk_result result = bk_large_place_raw(
        find->large, &placed, place - placed.start, &raw_at);
    *byte = bk_large_pages_before(&find->large->pages, placed.index).bytes + raw_at;
    return result;
}

static blk_result find_answer(
    blk_large_find *find, const find_page *page, const blk_match *found, bk_large_match *match) {
    uint32_t raw_at = 0;
    BK_ASSERT(found->start >= page->placed.start);
    BK_ASSERT(found->start < page->end);
    blk_result result = bk_large_place_raw(
        find->large, &page->placed, (uint32_t)found->start - page->placed.start, &raw_at);
    if (result != BLK_OK) return result;
    uint64_t end = 0;
    result = find_end_byte(find, (uint32_t)found->end, &end);
    if (result != BLK_OK) return result;
    *match = (bk_large_match){.start = page->byte + raw_at,
        .end = end,
        .text_bytes = (uint32_t)(found->end - found->start),
        .is_found = true};
    return BLK_OK;
}

// Forward -----------------------------------------------------------------------------------------

static uint64_t find_file_end(const blk_large_find *find) {
    const bk_large_pages *pages = &find->large->pages;
    return bk_large_pages_before(pages, pages->count).bytes;
}

// The page of a byte, and the place of that byte.
static blk_result find_from(
    blk_large_find *find, const bk_large_wanted *wanted, uint64_t from, find_page *page) {
    if (from >= find_file_end(find)) return BLK_NOTHING_TO_DO;
    const blk_result result = find_page_show(find, wanted, from, page);
    if (result != BLK_OK) return result;
    uint32_t text_at = 0;
    const blk_result placed = bk_large_place_text(
        find->large, &page->placed, (uint32_t)(from - page->byte), &text_at);
    page->at = page->placed.start + text_at;
    return placed;
}

static uint64_t find_page_end(const blk_large_find *find, const find_page *page) {
    return bk_large_pages_before(&find->large->pages, page->placed.index + 1U).bytes;
}

blk_result bk_large_find_next(
    blk_large_find *find, const bk_large_wanted *wanted, uint64_t *from, bk_large_match *match) {
    BK_ASSERT(match != NULL);
    *match = (bk_large_match){.is_found = false};
    find_page page;
    blk_result result = find_from(find, wanted, *from, &page);
    if (result != BLK_OK) return result;
    blk_search search;
    const blk_match range = {.start = page.at, .end = page.reach};
    result = find_open(find, wanted, &range, &search);
    if (result != BLK_OK) return result;
    blk_match found = {.start = 0};
    if (find_go(&search, &found) && found.start < page.end) {
        return find_answer(find, &page, &found, match);
    }
    *from = find_page_end(find, &page);
    return BLK_OK;
}

// Backwards ---------------------------------------------------------------------------------------

static uint32_t find_letter_after(const blk_text *text, uint32_t place) {
    blk_place letter = {.byte = 0};
    for (uint32_t more = 1; more < LETTER_BYTES_MAX; more += 1) {
        if (blk_text_place(text, (uint64_t)place + more, &letter) == BLK_OK) return place + more;
    }
    return place + LETTER_BYTES_MAX;
}

// The last match that starts from `start` on and before where the page is asked, or none. Matches
// may be one over another, as `aa` in `aaa`, and a search says only the first of those. So it looks
// for one after the middle of what is left, and then in the half that may have the last one.
static blk_result find_last(blk_large_find *find, const bk_large_wanted *wanted, uint32_t start,
    const find_page *page, blk_match *last) {
    const blk_text *text = page->placed.text;
    uint32_t low = start;
    uint32_t high = page->at;
    uint32_t middle = start; // First in all of it, as usually there is none.
    while (low < high) {
        BK_ASSERT(low <= middle);
        const uint32_t reach = high + find_match_max(wanted) - 1U;
        const uint32_t reach_max = reach < page->reach
                                       ? (uint32_t)bk_large_place_letter(text, reach).byte
                                       : page->reach;
        blk_search search;
        const blk_match range = {.start = middle, .end = reach_max};
        const blk_result result = find_open(find, wanted, &range, &search);
        if (result != BLK_OK) return result;
        blk_match found = {.start = 0};
        if (find_go(&search, &found) && found.start < high) {
            *last = found;
            low = find_letter_after(text, (uint32_t)found.start);
        } else {
            high = middle;
        }
        if (low < high) {
            middle = (uint32_t)bk_large_place_letter(text, low + ((high - low) / 2U)).byte;
        }
    }
    return BLK_OK;
}

blk_result bk_large_find_before(
    blk_large_find *find, const bk_large_wanted *wanted, uint64_t *from, bk_large_match *match) {
    BK_ASSERT(match != NULL);
    BK_ASSERT(*from <= find_file_end(find));
    *match = (bk_large_match){.is_found = false};
    if (*from == 0) return BLK_NOTHING_TO_DO;
    find_page page;
    blk_result result = find_from(find, wanted, *from - 1U, &page);
    if (result != BLK_OK) return result;
    page.at = page.end;
    if (*from < find_page_end(find, &page)) {
        uint32_t text_at = 0;
        result = bk_large_place_text(
            find->large, &page.placed, (uint32_t)(*from - page.byte), &text_at);
        if (result != BLK_OK) return result;
        page.at = page.placed.start + text_at;
    }
    // By parts from the end, as the last match of many is wanted.
    while (page.at > page.placed.start) {
        const uint32_t left = page.at - page.placed.start;
        const uint32_t start =
            left <= BACK_BYTES
                ? page.placed.start
                : (uint32_t)bk_large_place_letter(page.placed.text, page.at - BACK_BYTES).byte;
        blk_match last = {.start = 0, .end = 0};
        result = find_last(find, wanted, start, &page, &last);
        if (result != BLK_OK) return result;
        if (last.end > 0) return find_answer(find, &page, &last, match);
        page.at = start;
    }
    *from = page.byte;
    return BLK_OK;
}

// Replacing ---------------------------------------------------------------------------------------

// What one command replaces.
typedef struct find_batch {
    uint32_t count;
    uint32_t reached; // The page where the last one ends.
    uint32_t parts;   // The most that they are for undo: one in each page that a match has.
    uint64_t bytes;   // And their text, the old one and the new one.
    uint32_t changed; // Of `count`, up to the last one that is not the new text already.
    uint32_t last;    // The page where that one ends.
    uint32_t skipped;
    uint32_t end; // Of the last match.
    bool is_over; // There are no more in the page.
} find_batch;

// The page of the end of a match, and whether some page from the first one cannot be edited.
static bool find_can_edit(
    const blk_large_find *find, uint32_t start, uint32_t end, uint32_t *last) {
    uint32_t slot = 0;
    uint32_t place = 0;
    bool can_edit = true;
    while (slot < find->count && place < end) {
        const uint32_t index = find->pages[slot].index;
        place += find->pages[slot].text_bytes;
        slot += 1;
        if (place <= start) continue;
        *last = index;
        const bk_large_page *page = bk_large_pages_at(&find->large->pages, index);
        if (bk_large_page_is(page, BK_LARGE_EDITED)) continue;
        if (bk_large_page_is(page, BK_LARGE_INVALID)) can_edit = false;
    }
    return can_edit;
}

static bool find_is_same(const blk_large_find *find, const blk_match *found, blk_piece text) {
    const blk_text *whole = blk_document_text(find->document);
    if (found->end - found->start != text.text_bytes) return false;
    uint64_t same = 0;
    while (same < text.text_bytes) {
        const uint8_t *letters = NULL;
        uint64_t count = 0;
        const blk_result chunk = blk_text_chunk(whole, found->start + same, &letters, &count);
        BK_ASSERT(chunk == BLK_OK);
        BK_ASSERT(count > 0);
        if (count > text.text_bytes - same) count = text.text_bytes - same;
        if (!bk_memory_is_equal(letters, &text.text[same], count)) return false;
        same += count;
    }
    return true;
}

// Whether one match more fits in a step of undo that has nothing else. A batch that does not could
// not go on after saving either.
static bool find_fits(const blk_large_find *find, const blk_match *found, uint32_t last,
    uint64_t new_bytes, find_batch *batch) {
    const bk_large_history *history = &find->large->history;
    BK_ASSERT(last >= batch->reached);
    const uint32_t parts = batch->parts + (last - batch->reached) + 1U;
    const uint64_t bytes = batch->bytes + (found->end - found->start) + new_bytes;
    if (batch->count > 0 && !bk_large_history_fits(history, parts, bytes, false)) return false;
    batch->reached = last;
    batch->parts = parts;
    batch->bytes = bytes;
    return true;
}

static blk_result find_collect(blk_large_find *find, const bk_large_wanted *wanted,
    const find_page *page, blk_piece text, find_batch *batch) {
    const uint32_t bytes_max = find->large->limits.page_bytes;
    blk_search search;
    const blk_match range = {.start = page->at, .end = page->reach};
    const blk_result result = find_open(find, wanted, &range, &search);
    if (result != BLK_OK) return result;
    *batch = (find_batch){
        .end = page->at, .last = page->placed.index, .reached = page->placed.index};
    while (batch->count < BK_LARGE_MATCHES_MAX) {
        if (batch->count > 0 && (batch->count + 1U) * text.text_bytes > bytes_max) return BLK_OK;
        blk_match found = {.start = 0};
        if (!find_go(&search, &found) || found.start >= page->end) {
            batch->is_over = true;
            return BLK_OK;
        }
        uint32_t last = batch->last;
        const bool can_edit = find_can_edit(
            find, (uint32_t)found.start, (uint32_t)found.end, &last);
        // The ones that are skipped go together, and not with the others.
        if (can_edit ? batch->skipped > 0 : batch->count > 0) return BLK_OK;
        if (can_edit && !find_fits(find, &found, last, text.text_bytes, batch)) return BLK_OK;
        batch->end = (uint32_t)found.end;
        if (!can_edit) {
            batch->skipped += 1U;
            continue;
        }
        find->matches[batch->count] = (blk_edit){.start = found.start - page->placed.start,
            .end = found.end - page->placed.start,
            .text = text.text,
            .text_bytes = text.text_bytes};
        batch->count += 1U;
        if (find_is_same(find, &found, text)) continue;
        batch->changed = batch->count;
        batch->last = last;
    }
    return BLK_OK;
}

static blk_result find_replace(blk_large_find *find, const find_page *page, const find_batch *batch,
    blk_piece text, bk_large_replaced *replaced) {
    blk_large *large = find->large;
    const uint32_t count = batch->changed;
    const uint64_t new_bytes = count * text.text_bytes;
    uint64_t old_bytes = 0;
    BK_ASSERT(count > 0);
    for (uint32_t index = 0; index < count; index += 1) {
        old_bytes += find->matches[index].end - find->matches[index].start;
    }
    const uint32_t more = new_bytes > old_bytes ? (uint32_t)(new_bytes - old_bytes) : 0U;
    blk_result result = bk_large_window_reach(large, page->placed.index, batch->last, more);
    if (result != BLK_OK) return result;
    const uint32_t start = bk_large_window_start(
        large, bk_large_window_find(large, page->placed.index));
    for (uint32_t index = 0; index < count; index += 1) {
        find->matches[index].start += start;
        find->matches[index].end += start;
    }
    const blk_command command = {.size = sizeof(command),
        .flags = BLK_COMMAND_FORGETS,
        .edits = find->matches,
        .count = count};
    result = bk_large_window_command(large, &command);
    if (result != BLK_OK) return result;
    const uint32_t flags = BK_LARGE_FOLLOW_KEEPS_UNDO |
                           (replaced->has_changed ? BK_LARGE_FOLLOW_CONTINUES : 0U);
    result = bk_large_follow(large, flags);
    if (result != BLK_OK) return result;
    const uint64_t old_end = find->matches[count - 1U].end;
    replaced->next = bk_large_place_end_byte(large, (uint32_t)(old_end + new_bytes - old_bytes));
    replaced->count += count;
    replaced->has_changed = true;
    return BLK_OK;
}

blk_result bk_large_find_replace(blk_large_find *find, const bk_large_wanted *wanted,
    blk_piece text, bk_large_replaced *replaced) {
    BK_ASSERT(replaced != NULL);
    BK_ASSERT(text.text != NULL || text.text_bytes == 0);
    if (text.text_bytes > find->large->limits.window_bytes) return BLK_LIMIT_REACHED;
    find_page page;
    blk_result result = find_from(find, wanted, replaced->next, &page);
    if (result != BLK_OK) return result;
    find_batch batch;
    result = find_collect(find, wanted, &page, text, &batch);
    if (result != BLK_OK) return result;
    if (batch.changed > 0) return find_replace(find, &page, &batch, text, replaced);
    uint64_t next = find_page_end(find, &page);
    if (!batch.is_over || batch.end > page.end) {
        result = find_end_byte(find, batch.end, &next);
        if (result != BLK_OK) return result;
    }
    replaced->next = next;
    replaced->count += batch.count;
    replaced->skipped += batch.skipped;
    return BLK_OK;
}

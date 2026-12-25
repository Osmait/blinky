#include "large/file.h"

#include "base/assert.h"
#include "blinky.h"
#include "blinky_large.h"
#include "large/count.h"
#include "large/pages.h"
#include "large/places.h"
#include "large/source.h"
#include "large/store.h"
#include "large/structs.h"
#include "large/undo.h"
#include "large/window.h"

#include <stdbool.h>
#include <stddef.h>
#include <stdint.h>

#define MARK_BYTES 3U
#define SHORT_BYTES (2U * (uint64_t)BK_LARGE_MARGIN_BYTES)
#define NOT_OF_FILE (BK_LARGE_EDITED | BK_LARGE_GONE)

// The ones that are gone go away for good, and the window keeps its own.
static void file_sweep(blk_large *large) {
    uint32_t gone = 0;
    uint32_t slot = 0;
    for (uint32_t index = 0; index < large->pages.count; index += 1) {
        const bool is_gone = bk_large_page_is(
            bk_large_pages_at(&large->pages, index), BK_LARGE_GONE);
        gone += is_gone ? 1U : 0U;
        if (slot == large->shown_count || large->shown[slot].index != index) continue;
        BK_ASSERT(!is_gone);
        large->shown[slot].index -= gone;
        slot += 1;
    }
    BK_ASSERT(slot == large->shown_count);
    if (gone > 0) bk_large_pages_sweep(&large->pages);
}

// Saving
// --------------------------------------------------------------------------------------------

// The `\n` that goes after a `\r` alone is of the page that has it. It may be some pages before, if
// the ones between them are empty.
static void file_join_break(blk_large *large, uint32_t index) {
    uint32_t at = index;
    BK_ASSERT(index > 0);
    while (at > 1 && bk_large_pages_at(&large->pages, at - 1U)->bytes == 0) {
        at -= 1;
        bk_large_page empty = *bk_large_pages_at(&large->pages, at);
        empty.where += 1U;
        bk_large_page_flags_set(&empty, bk_large_page_flags(&empty) & ~BK_LARGE_AFTER_CR);
        bk_large_pages_set(&large->pages, at, &empty);
    }
    bk_large_page page = *bk_large_pages_at(&large->pages, at - 1U);
    page.bytes += 1U;
    page.sum = 0;
    bk_large_pages_set(&large->pages, at - 1U, &page);
}

static void file_page_saved(blk_large *large, uint32_t index, uint64_t where) {
    bk_large_page page = *bk_large_pages_at(&large->pages, index);
    uint32_t flags = bk_large_page_flags(&page);
    BK_ASSERT((flags & BK_LARGE_GONE) == 0);
    if ((flags & BK_LARGE_EDITED) != 0) {
        if (page.where != BK_LARGE_NOWHERE)
            bk_large_store_free(&large->store, (uint32_t)page.where);
        flags &= BK_LARGE_KNOWN | BK_LARGE_SETTLED | (page.breaks > 0 ? BK_LARGE_PAIRS : 0U);
    }
    if ((flags & BK_LARGE_PLUS) != 0) {
        page.sum = 0;
        if (page.bytes == 1) {
            file_join_break(large, index);
            page.bytes = 0;
        }
        flags &= ~BK_LARGE_PLUS;
    }
    page.where = where;
    bk_large_page_flags_set(&page, flags);
    bk_large_pages_set(&large->pages, index, &page);
}

// A page that was split and has nothing now is of no use, if there is another one with its number.
static void file_empty_go(blk_large *large) {
    for (uint32_t index = 1; index < large->pages.count; index += 1) {
        bk_large_page page = *bk_large_pages_at(&large->pages, index);
        const uint32_t before = bk_large_page_number(bk_large_pages_at(&large->pages, index - 1U));
        if (page.bytes > 0 || bk_large_page_number(&page) != before) continue;
        if (bk_large_window_find(large, index) < large->shown_count) continue;
        bk_large_page_flags_set(&page, bk_large_page_flags(&page) | BK_LARGE_GONE);
        bk_large_pages_set(&large->pages, index, &page);
    }
}

void bk_large_saved(blk_large *large) {
    bk_large_undo_forget_gone(large);
    file_empty_go(large);
    file_sweep(large);
    uint64_t where = large->has_mark ? MARK_BYTES : 0U;
    for (uint32_t index = 0; index < large->pages.count; index += 1) {
        const uint32_t bytes = bk_large_pages_at(&large->pages, index)->bytes;
        const bool is_break = bytes == 1 &&
                              bk_large_page_is(
                                  bk_large_pages_at(&large->pages, index), BK_LARGE_PLUS);
        file_page_saved(large, index, where + (is_break ? 1U : 0U));
        where += bytes;
    }
    large->file_bytes = where;
    large->file_age += 1U;
    BK_ASSERT(large->store.free_count == large->store.count);
}

// Growing
// -------------------------------------------------------------------------------------------

// The text of a page of the window is a longer one now. Only its end changes in the document.
static blk_result file_show_again(blk_large *large, uint32_t slot) {
    blk_piece text = {.text = NULL};
    const blk_result read = bk_large_page_text(large, large->shown[slot].index, &text);
    if (read != BLK_OK) return read;
    const blk_text *shown = blk_document_text(large->document);
    const uint32_t start = bk_large_window_start(large, slot);
    const uint32_t bytes = large->shown[slot].text_bytes;
    uint32_t same = 0;
    while (same < bytes && same < text.text_bytes) {
        const uint8_t *letters = NULL;
        uint64_t count = 0;
        const blk_result chunk = blk_text_chunk(shown, (uint64_t)start + same, &letters, &count);
        BK_ASSERT(chunk == BLK_OK);
        BK_ASSERT(count > 0);
        uint32_t at = 0;
        while (at < count && same + at < bytes && same + at < text.text_bytes &&
               letters[at] == text.text[same + at]) {
            at += 1;
        }
        same += at;
        if (at < count) break;
    }
    // Both texts are the same up to there, so it is inside of a letter in both or in none.
    same = (uint32_t)bk_large_place_letter(shown, start + same).byte - start;
    const blk_piece rest = {.text = &text.text[same], .text_bytes = text.text_bytes - same};
    const blk_result result = bk_large_window_edit(large, start + same, start + bytes, rest);
    if (result != BLK_OK) return result;
    large->shown[slot].text_bytes = (uint32_t)text.text_bytes;
    bk_large_window_seen(large);
    return BLK_OK;
}

// The last page has more bytes, up to the usual ones, and how it ends is not known any more.
static uint64_t file_extend(blk_large *large, uint32_t index, uint64_t more) {
    bk_large_page page = *bk_large_pages_at(&large->pages, index);
    const uint32_t page_bytes = large->limits.page_bytes;
    const uint32_t room = page.bytes < page_bytes ? page_bytes - page.bytes : 0U;
    const uint32_t taken = more < room ? (uint32_t)more : room;
    BK_ASSERT(!bk_large_page_is(&page, NOT_OF_FILE | BK_LARGE_PLUS));
    page.bytes += taken;
    page.breaks = 0;
    page.sum = 0;
    // The first bytes of a file may be a mark, if there was none yet.
    const bool is_first = index == 0 && large->file_bytes == 0;
    bk_large_page_flags_set(&page, is_first ? 0U : bk_large_page_flags(&page) & BK_LARGE_SETTLED);
    bk_large_pages_set(&large->pages, index, &page);
    return taken;
}

blk_result bk_large_grow(blk_large *large, uint64_t file_bytes) {
    BK_ASSERT(file_bytes > large->file_bytes);
    bk_large_pages *pages = &large->pages;
    const uint64_t file_before = large->file_bytes;
    const uint32_t count_before = pages->count;
    const uint32_t last = count_before - 1U;
    const uint32_t page_bytes = large->limits.page_bytes;
    const bk_large_page page_before = *bk_large_pages_at(pages, last);
    const bool is_apart = bk_large_page_is(&page_before, NOT_OF_FILE | BK_LARGE_PLUS);
    uint64_t left = file_bytes - file_before;
    if ((left / page_bytes) + 1U > pages->count_max - pages->count) return BLK_LIMIT_REACHED;
    if (!is_apart) left -= file_extend(large, last, left);
    large->file_bytes = file_bytes;
    // After a page with a text of its own, the first one starts just there.
    uint32_t flags = is_apart ? BK_LARGE_SETTLED : 0U;
    while (left > 0) {
        const bk_large_page page = {
            .where = file_bytes - left,
            .bytes = left < page_bytes ? (uint32_t)left : page_bytes,
            .number_and_flags = flags,
        };
        if (!bk_large_pages_add(pages, &page)) break;
        left -= page.bytes;
        flags = 0;
    }
    const uint32_t slot = bk_large_window_find(large, last);
    blk_result result = left > 0 ? BLK_LIMIT_REACHED : BLK_OK;
    if (result == BLK_OK && !is_apart && slot < large->shown_count) {
        result = file_show_again(large, slot);
    }
    if (result != BLK_OK) {
        bk_large_pages_cut(pages, count_before);
        bk_large_pages_set(pages, last, &page_before);
        large->file_bytes = file_before;
        return result;
    }
    large->file_age += 1U;
    large->edits += 1U;
    return BLK_OK;
}

// Another file
// --------------------------------------------------------------------------------------

static void file_page_forget(blk_large *large, uint32_t index, uint64_t file_bytes) {
    bk_large_page page = *bk_large_pages_at(&large->pages, index);
    BK_ASSERT(!bk_large_page_is(&page, NOT_OF_FILE));
    uint64_t end = page.where + bk_large_page_file_bytes(&page);
    if (index == 0) page.where = 0;
    if (end > file_bytes) end = file_bytes;
    const bool is_out = page.where >= file_bytes && index > 0;
    page.bytes = is_out ? 0U : (uint32_t)(end - page.where);
    page.breaks = 0;
    page.sum = 0;
    // Its start was moved to the one of a letter, and that one may be another now. It moves again,
    // but not after a text that was edited.
    const bool is_after_edited = index > 0 &&
                                 bk_large_page_is(
                                     bk_large_pages_at(&large->pages, index - 1U), BK_LARGE_EDITED);
    const uint32_t settled = is_after_edited ? BK_LARGE_SETTLED : 0U;
    bk_large_page_flags_set(&page, is_out ? BK_LARGE_GONE : settled);
    bk_large_pages_set(&large->pages, index, &page);
}

// Some pages that nobody knows, one after the other in the file, share its bytes again: a page of a
// few bytes has no room to move its start, and joining one with another has no end.
static void file_run_share(blk_large *large, uint32_t first, uint32_t last, uint64_t bytes) {
    const uint32_t count = last - first + 1U;
    uint64_t each = (bytes + count - 1U) / count;
    if (each < large->limits.page_bytes) each = large->limits.page_bytes;
    BK_ASSERT(each <= bk_large_raw_max(large->limits.page_bytes));
    uint64_t where = bk_large_pages_at(&large->pages, first)->where;
    uint64_t left = bytes;
    for (uint32_t index = first; index <= last; index += 1) {
        bk_large_page page = *bk_large_pages_at(&large->pages, index);
        page.where = where;
        page.bytes = (uint32_t)(left < each + SHORT_BYTES ? left : each);
        const bool is_first = index == first;
        if (!is_first) bk_large_page_flags_set(&page, page.bytes == 0 ? BK_LARGE_GONE : 0U);
        bk_large_pages_set(&large->pages, index, &page);
        where += page.bytes;
        left -= page.bytes;
    }
    BK_ASSERT(left == 0);
}

static void file_share(blk_large *large) {
    const bk_large_pages *pages = &large->pages;
    uint32_t first = 0;
    while (first < pages->count) {
        const bk_large_page *page = bk_large_pages_at(pages, first);
        if (bk_large_page_is(page, NOT_OF_FILE)) {
            first += 1;
            continue;
        }
        uint64_t end = page->where + page->bytes;
        const uint64_t start = page->where;
        uint32_t last = first;
        while (last + 1U < pages->count) {
            const bk_large_page *next = bk_large_pages_at(pages, last + 1U);
            if (bk_large_page_is(next, NOT_OF_FILE) || next->where != end) break;
            end += next->bytes;
            last += 1;
        }
        file_run_share(large, first, last, end - start);
        first = last + 1U;
    }
}

blk_result bk_large_replace(blk_large *large, uint64_t file_bytes) {
    const uint32_t page_bytes = large->limits.page_bytes;
    const uint64_t more = file_bytes > large->file_bytes ? file_bytes - large->file_bytes : 0U;
    const uint32_t room = large->pages.count_max - large->pages.count;
    if (more > 0 && (more / page_bytes) + 1U > room) return BLK_LIMIT_REACHED;
    const blk_result result = bk_large_window_empty(large);
    if (result != BLK_OK) return result;
    bk_large_undo_clear(large);
    for (uint32_t index = 0; index < large->pages.count; index += 1) {
        const bk_large_page *page = bk_large_pages_at(&large->pages, index);
        if (!bk_large_page_is(page, NOT_OF_FILE)) file_page_forget(large, index, file_bytes);
    }
    file_share(large);
    file_sweep(large);
    bk_large_pages_number(&large->pages);
    large->has_mark = large->has_mark &&
                      bk_large_page_is(bk_large_pages_at(&large->pages, 0), BK_LARGE_EDITED);
    if (file_bytes < large->file_bytes) large->file_bytes = file_bytes;
    large->file_age += 1U;
    large->edits += 1U;
    return more == 0 ? BLK_OK : bk_large_grow(large, file_bytes);
}

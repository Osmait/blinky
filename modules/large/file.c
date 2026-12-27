#include "large/file.h"

#include "base/assert.h"
#include "blinky.h"
#include "blinky_large.h"
#include "large/count.h"
#include "large/history.h"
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
    bool was_gone = false;
    for (uint32_t index = 0; index < large->pages.count; index += 1) {
        bk_large_page page = *bk_large_pages_at(&large->pages, index);
        const bool is_gone = bk_large_page_is(&page, BK_LARGE_GONE);
        gone += is_gone ? 1U : 0U;
        if (was_gone && !is_gone) {
            // What was just before it went away, and the page that is there now ends its lines.
            bk_large_page_flags_set(&page, bk_large_page_flags(&page) & ~BK_LARGE_AFTER_CR);
            bk_large_pages_set(&large->pages, index, &page);
        }
        was_gone = is_gone;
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
    large->history.is_saved = true;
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

// From which page on there is nothing, and undo needs none of them. It looks for a page by its
// number, and another piece with the same number is as good for it.
static uint32_t file_idle_from(const blk_large *large, uint32_t undo_end) {
    const bk_large_pages *pages = &large->pages;
    BK_ASSERT(pages->count > 0);
    const uint32_t live = bk_large_pages_live_before(pages, pages->count);
    uint32_t first = pages->count;
    if (live == pages->count) return first;
    uint32_t number = bk_large_page_number(bk_large_pages_at(pages, first - 1U));
    while (first > live + 1U) {
        // The only page of the window stays.
        if (large->shown_count > 0 && large->shown[0].index == first - 1U) break;
        if (bk_large_page_is(bk_large_pages_at(pages, first - 1U), BK_LARGE_GONE)) break;
        const uint32_t before = bk_large_page_number(bk_large_pages_at(pages, first - 2U));
        if (number != before && number < undo_end) break;
        number = before;
        first -= 1U;
    }
    BK_ASSERT(first > 0);
    return first;
}

// The window does not have the pages from one on, which are empty.
static void file_hide_from(blk_large *large, uint32_t first) {
    while (large->shown_count > 1 && large->shown[large->shown_count - 1U].index >= first) {
        BK_ASSERT(large->shown[large->shown_count - 1U].text_bytes == 0);
        large->shown_count -= 1U;
    }
    BK_ASSERT(large->shown_count == 0 || large->shown[large->shown_count - 1U].index < first);
}

// The last page of the first `count` that is of the file, before the ones that somebody edited.
static uint32_t file_end_of(const bk_large_pages *pages, uint32_t count) {
    BK_ASSERT(count > 0);
    BK_ASSERT(count <= pages->count);
    uint32_t index = count - 1U;
    while (index > 0 && bk_large_page_is(bk_large_pages_at(pages, index), BK_LARGE_EDITED)) {
        index -= 1;
    }
    return index;
}

// What comes after a page is not what the file has there. If its last line ends with a `\r` it has
// to keep it, and that is known when the page is read again. A page whose lines all end in the same
// way has no `\r` alone, and undo needs its lines to find the places of the ones after it.
static void file_end_forget(blk_large *large, uint32_t index) {
    bk_large_page page = *bk_large_pages_at(&large->pages, index);
    if (bk_large_page_is(&page, BK_LARGE_EDITED | BK_LARGE_PLUS)) return;
    if (page.bytes > 0 && !bk_large_page_is(&page, BK_LARGE_MIXED)) return;
    page.breaks = 0;
    page.sum = 0;
    bk_large_page_flags_set(&page, bk_large_page_flags(&page) & (BK_LARGE_SETTLED | BK_LARGE_GONE));
    bk_large_pages_set(&large->pages, index, &page);
}

// A page of the last `left` bytes of the file. Answers how many it has.
static uint32_t file_add(blk_large *large, uint64_t left, uint32_t flags) {
    const uint32_t page_bytes = large->limits.page_bytes;
    const bk_large_page page = {
        .where = large->file_bytes - left,
        .bytes = left < page_bytes ? (uint32_t)left : page_bytes,
        .number_and_flags = flags,
    };
    const bool is_added = bk_large_pages_add(&large->pages, &page);
    BK_ASSERT(is_added);
    BK_ASSERT(page.bytes > 0 || left == 0);
    return page.bytes;
}

// The window has a page whose end is another one, or that has something else after it.
static blk_result file_end_show(blk_large *large, uint32_t index, bool is_apart) {
    const uint32_t slot = bk_large_window_find(large, index);
    if (slot == large->shown_count) return BLK_OK;
    if (!is_apart) return file_show_again(large, slot);
    if (bk_large_page_is(bk_large_pages_at(&large->pages, index), BK_LARGE_KNOWN)) return BLK_OK;
    blk_piece raw = {.text = NULL};
    return bk_large_page_read(large, index, &raw);
}

// Where the last bytes of the file go.
typedef struct file_growth {
    uint32_t end;     // The last page that is of the file.
    uint32_t idle;    // From here on the pages have nothing, and only redo needs them.
    uint32_t more;    // The pages that are new.
    uint32_t least;   // The same, if there were no redo.
    bool is_apart;    // They do not go on with what `end` has.
    bool is_its_own;  // Or they do, but redo takes that page away whole.
    bool has_no_redo; // Nothing can be redone after them.
} file_growth;

static uint32_t file_pages_of(uint64_t bytes, uint32_t page_bytes) {
    BK_ASSERT(page_bytes > 0);
    const uint64_t whole = bytes / page_bytes;
    const uint64_t pages = whole + (bytes % page_bytes == 0 ? 0U : 1U);
    return pages < UINT32_MAX ? (uint32_t)pages : UINT32_MAX;
}

static file_growth file_growth_of(const blk_large *large, uint64_t bytes) {
    const bk_large_pages *pages = &large->pages;
    const uint32_t page_bytes = large->limits.page_bytes;
    file_growth growth = {.idle = file_idle_from(large, bk_large_undo_pages(large, false))};
    growth.end = file_end_of(pages, growth.idle);
    const bk_large_page *end = bk_large_pages_at(pages, growth.end);
    // The last bytes of the file may be the ones that an edited page had.
    growth.is_apart = growth.end + 1U < growth.idle ||
                      bk_large_page_is(end, NOT_OF_FILE | BK_LARGE_PLUS) ||
                      end->where + end->bytes != large->file_bytes;
    // What redo takes away whole has nothing of what comes now, except the end of a letter or of a
    // line break that it started.
    growth.is_its_own = !growth.is_apart && growth.idle == pages->count &&
                        bk_large_undo_takes(large, bk_large_page_number(end));
    const uint32_t room = end->bytes < page_bytes ? page_bytes - end->bytes : 0U;
    const uint64_t left = bytes > room ? bytes - room : 0U;
    growth.more = file_pages_of(bytes, page_bytes);
    growth.least = growth.is_apart ? growth.more : file_pages_of(left, page_bytes);
    if (!growth.is_its_own) growth.more = growth.least;
    return growth;
}

// The pages with no text at the end are what is left there of something that was deleted, or that
// was undone. What comes now has to go just after the last bytes of the file, as it may end a line
// break or a letter that they started. The ones that nobody needs go away here.
static void file_idle_go(blk_large *large) {
    const uint32_t first = file_idle_from(large, bk_large_undo_pages(large, true));
    if (first == large->pages.count) return;
    file_hide_from(large, first);
    bk_large_pages_cut(&large->pages, first);
}

// The last page may have to be read, and then nothing has changed if it is not there yet. Reading
// it says where the first of the new pages starts, so that one is in the table before: in the place
// of one that only redo needs, or that is free.
static blk_result file_grow(blk_large *large, uint64_t file_bytes, const file_growth *growth) {
    bk_large_pages *pages = &large->pages;
    const uint64_t file_before = large->file_bytes;
    const uint32_t shown_before = large->shown_count;
    const uint32_t count_before = pages->count;
    const bk_large_page end_before = *bk_large_pages_at(pages, growth->end);
    bk_large_page idle_before = {.where = 0};
    if (growth->idle < count_before) idle_before = *bk_large_pages_at(pages, growth->idle);
    BK_ASSERT(growth->more <= pages->count_max - growth->idle);
    bk_large_pages_cut(pages, growth->idle);
    file_hide_from(large, growth->idle);
    uint64_t left = file_bytes - file_before;
    if (growth->is_apart) {
        file_end_forget(large, growth->end);
    } else {
        left -= file_extend(large, growth->end, growth->is_its_own ? 0U : left);
    }
    large->file_bytes = file_bytes;
    // The first one may start just where the bytes do, as the page before it has nothing of them.
    if (left > 0) left -= file_add(large, left, growth->is_apart ? BK_LARGE_SETTLED : 0U);
    const blk_result result = file_end_show(large, growth->end, growth->is_apart);
    if (result != BLK_OK) {
        bk_large_pages_cut(pages, growth->idle);
        bk_large_pages_set(pages, growth->end, &end_before);
        bk_large_pages_put_back(pages, count_before, &idle_before);
        large->shown_count = shown_before;
        large->file_bytes = file_before;
        return result;
    }
    while (left > 0) left -= file_add(large, left, 0);
    if (growth->has_no_redo) bk_large_history_cut(&large->history);
    large->file_age += 1U;
    large->edits += 1U;
    return BLK_OK;
}

blk_result bk_large_grow(blk_large *large, uint64_t file_bytes) {
    BK_ASSERT(file_bytes > large->file_bytes);
    const bk_large_pages *pages = &large->pages;
    file_idle_go(large);
    file_growth growth = file_growth_of(large, file_bytes - large->file_bytes);
    const uint32_t room = pages->count_max - growth.idle;
    if (growth.least > room) return BLK_LIMIT_REACHED;
    growth.has_no_redo = growth.idle < pages->count;
    if (growth.more > room) {
        // There is room for them if redo goes away.
        growth.more = growth.least;
        growth.is_its_own = false;
        growth.has_no_redo = true;
    }
    const uint32_t last = bk_large_page_number(bk_large_pages_at(pages, growth.idle - 1U));
    if (growth.more >= BK_LARGE_NUMBERS_MAX - last) return BLK_LIMIT_REACHED;
    return file_grow(large, file_bytes, &growth);
}

// Another file
// --------------------------------------------------------------------------------------

static void file_page_forget(blk_large *large, uint32_t index, uint64_t file_bytes) {
    bk_large_page page = *bk_large_pages_at(&large->pages, index);
    BK_ASSERT(!bk_large_page_is(&page, NOT_OF_FILE));
    uint64_t end = page.where + bk_large_page_file_bytes(&page);
    // The first one starts after the mark, that may not be there now. If it starts later, what was
    // before it was deleted.
    const bool is_start = index == 0 && page.where <= MARK_BYTES;
    if (is_start) page.where = 0;
    if (end > file_bytes) end = file_bytes;
    const bool is_out = page.where >= file_bytes && !is_start;
    page.bytes = is_out ? 0U : (uint32_t)(end - page.where);
    page.breaks = 0;
    page.sum = 0;
    // Its start was moved to the one of a letter, and that one may be another now. It moves again.
    bk_large_page_flags_set(&page, is_out ? BK_LARGE_GONE : 0U);
    bk_large_pages_set(&large->pages, index, &page);
}

// Whether the start of some pages stays where it is. What is before them may not be what the file
// has there. And if they are the first ones, a mark may not fit in them, with others after them.
static bool file_run_is_settled(
    const blk_large *large, uint32_t first, uint32_t last, uint64_t bytes) {
    const bk_large_pages *pages = &large->pages;
    BK_ASSERT(first <= last);
    BK_ASSERT(last < pages->count);
    if (first > 0) return true;
    if (bytes >= MARK_BYTES) return false;
    for (uint32_t index = last + 1U; index < pages->count; index += 1) {
        if (!bk_large_page_is(bk_large_pages_at(pages, index), BK_LARGE_GONE)) return true;
    }
    return false;
}

// Some pages that nobody knows, one after the other in the file, share its bytes again: a page of a
// few bytes has no room to move its start, and joining one with another has no end.
static void file_run_share(blk_large *large, uint32_t first, uint32_t last, uint64_t bytes) {
    const uint32_t count = last - first + 1U;
    const uint32_t page_bytes = large->limits.page_bytes;
    // The usual ones, with the last ones empty. If they do not fit, all have the same: a page that
    // takes more than that would be longer each time that the file is another one.
    const bool is_usual = bytes <= (uint64_t)count * page_bytes;
    const uint64_t each = is_usual ? page_bytes : bytes / count;
    const uint32_t longer = is_usual ? 0U : (uint32_t)(bytes % count);
    BK_ASSERT(each + (longer > 0 ? 1U : 0U) <= bk_large_raw_max(page_bytes));
    uint64_t where = bk_large_pages_at(&large->pages, first)->where;
    uint64_t left = bytes;
    for (uint32_t index = first; index <= last; index += 1) {
        bk_large_page page = *bk_large_pages_at(&large->pages, index);
        page.where = where;
        const uint64_t own = each + (index - first < longer ? 1U : 0U);
        const bool is_tail = is_usual && left < each + SHORT_BYTES;
        page.bytes = (uint32_t)(is_tail || left < own ? left : own);
        uint32_t flags = file_run_is_settled(large, first, last, bytes) ? BK_LARGE_SETTLED : 0U;
        if (index > first) flags = page.bytes == 0 ? BK_LARGE_GONE : 0U;
        bk_large_page_flags_set(&page, flags);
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

// If all that is left was deleted, a page with no text stays.
static void file_keep_one(blk_large *large) {
    const bk_large_pages *pages = &large->pages;
    for (uint32_t index = 0; index < pages->count; index += 1) {
        if (!bk_large_page_is(bk_large_pages_at(pages, index), BK_LARGE_GONE)) return;
    }
    bk_large_page page = {
        .where = BK_LARGE_BLOCK_NONE,
        .number_and_flags = bk_large_pages_at(pages, 0)->number_and_flags,
    };
    bk_large_page_flags_set(&page, BK_LARGE_KNOWN | BK_LARGE_SETTLED | BK_LARGE_EDITED |
                                       (large->has_pairs ? BK_LARGE_PAIRS : 0U));
    bk_large_pages_set(&large->pages, 0, &page);
}

blk_result bk_large_replace(blk_large *large, uint64_t file_bytes) {
    const uint32_t page_bytes = large->limits.page_bytes;
    const uint64_t more = file_bytes > large->file_bytes ? file_bytes - large->file_bytes : 0U;
    const uint32_t room = large->pages.count_max - large->pages.count;
    if (file_pages_of(more, page_bytes) > room) return BLK_LIMIT_REACHED;
    const blk_result result = bk_large_window_empty(large);
    if (result != BLK_OK) return result;
    bk_large_undo_clear(large);
    for (uint32_t index = 0; index < large->pages.count; index += 1) {
        const bk_large_page *page = bk_large_pages_at(&large->pages, index);
        if (!bk_large_page_is(page, NOT_OF_FILE)) file_page_forget(large, index, file_bytes);
    }
    file_share(large);
    file_keep_one(large);
    const bool is_start_edited = bk_large_page_is(bk_large_pages_at(&large->pages, 0), NOT_OF_FILE);
    large->has_mark = large->has_mark && is_start_edited;
    large->has_pairs = large->has_pairs && is_start_edited;
    file_sweep(large);
    bk_large_pages_number(&large->pages);
    if (file_bytes < large->file_bytes) large->file_bytes = file_bytes;
    large->file_age += 1U;
    large->edits += 1U;
    return more == 0 ? BLK_OK : bk_large_grow(large, file_bytes);
}

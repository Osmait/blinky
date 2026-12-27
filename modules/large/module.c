// The functions of `blinky_large.h`. What an app says is checked here.
#define BLK_UNSTABLE
#include "blinky_large.h"

#include "base/app_memory.h"
#include "base/assert.h"

#include "blinky.h"
#include "large/copy.h"
#include "large/count.h"
#include "large/erase.h"
#include "large/file.h"
#include "large/follow.h"
#include "large/open.h"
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

#define PAGE_BYTES_MIN (1U << 16U)
#define PAGE_BYTES_MAX (1U << 20U)
#define PAGES_USUAL (1U << 18U)
#define PAGES_MORE 1024U // For the ones that grow and become several.
#define WINDOW_PAGES 4U
#define WINDOW_BYTES_USUAL (1U << 20U)
#define WINDOW_BYTES_LARGEST (WINDOW_PAGES * PAGE_BYTES_MAX) // Without asking for it.
#define WINDOW_BYTES_MIN (1U << 18U)
#define WINDOW_BYTES_MAX (1U << 28U)
#define FILE_BYTES_MORE ((uint64_t)1 << 30U)

#define EDITED_BYTES_USUAL ((uint64_t)16 << 20U)
#define EDITED_PAGES_USUAL 64U
#define EDITED_BYTES_MAX ((uint64_t)1 << 40U)
#define UNDO_BYTES_USUAL ((uint64_t)8 << 20U)
#define UNDO_BYTES_MIN ((uint64_t)1 << 16U)
#define UNDO_BYTES_MAX ((uint64_t)1 << 31U)
#define UNDO_BYTES_EACH 64U // Of text, for each record.

// In `next` of a page: its number, and its order in the ones with that number.
#define ORDER_BITS 32U

// For the edits of one command, which leave their pieces apart.
#define DOCUMENT_BYTES_MORE (1U << 20U)

#define ERASE_PARTS 32U // In each call. One is a page, or all the ones that go away whole.

#define PAGE_IS_SETTLED 1U
#define PAGE_END_IS_SETTLED 2U

// Creation ----------------------------------------------------------------------------------------

// Each page takes the same memory, so they are larger in a very long file. The window has four of
// them at least, or a page more would be too much of it.
static bool large_limits(const blk_large_options *own, bk_large_limits *limits) {
    if (own->file_bytes > UINT64_MAX / 2U) return false;
    const uint64_t file_bytes_max = own->file_bytes_max == 0 ? own->file_bytes + FILE_BYTES_MORE
                                                             : own->file_bytes_max;
    if (file_bytes_max < own->file_bytes) return false;
    const uint32_t window_bytes_max = own->window_bytes == 0 ? WINDOW_BYTES_LARGEST
                                                             : own->window_bytes;
    if (window_bytes_max < WINDOW_BYTES_MIN || window_bytes_max > WINDOW_BYTES_MAX) return false;
    uint32_t page_bytes = PAGE_BYTES_MIN;
    while (page_bytes < PAGE_BYTES_MAX && file_bytes_max / page_bytes > PAGES_USUAL &&
           page_bytes < window_bytes_max / WINDOW_PAGES) {
        page_bytes *= 2U;
    }
    uint32_t window_bytes = own->window_bytes;
    if (window_bytes == 0) {
        const uint32_t least = WINDOW_PAGES * page_bytes;
        window_bytes = least > WINDOW_BYTES_USUAL ? least : WINDOW_BYTES_USUAL;
    }
    const uint64_t pages_max = (file_bytes_max / page_bytes) + PAGES_MORE;
    if (pages_max > BK_LARGE_NUMBERS_MAX) return false;
    BK_ASSERT(page_bytes <= window_bytes / WINDOW_PAGES);
    uint64_t edited_bytes = own->edited_bytes_max;
    if (edited_bytes == 0) {
        const uint64_t least = EDITED_PAGES_USUAL * (uint64_t)page_bytes;
        edited_bytes = least > EDITED_BYTES_USUAL ? least : EDITED_BYTES_USUAL;
        if (edited_bytes < window_bytes) edited_bytes = window_bytes;
    }
    const uint64_t undo_bytes = own->undo_bytes_max == 0 ? UNDO_BYTES_USUAL : own->undo_bytes_max;
    if (edited_bytes < window_bytes || edited_bytes > EDITED_BYTES_MAX) return false;
    if (undo_bytes < UNDO_BYTES_MIN || undo_bytes > UNDO_BYTES_MAX) return false;
    *limits = (bk_large_limits){
        .page_bytes = page_bytes,
        .window_bytes = window_bytes,
        .pages_max = (uint32_t)pages_max,
        .anchors_max = own->anchors_max,
        .blocks_max = (uint32_t)(edited_bytes / BK_LARGE_BLOCK_BYTES),
        .records_max = (uint32_t)(undo_bytes / UNDO_BYTES_EACH),
        .undo_text_max = (uint32_t)undo_bytes,
        .document_more = DOCUMENT_BYTES_MORE,
    };
    return true;
}

blk_result blk_large_create(const blk_large_options *options, blk_large **large) {
    BK_ASSERT(options != NULL);
    BK_ASSERT(large != NULL);
    blk_large_options own;
    const blk_result known = bk_app_large_options_read(&own, options);
    if (known != BLK_OK) return known;
    if (own.reserved != 0) return BLK_UNSUPPORTED;
    if (own.read == NULL) return BLK_INVALID;
    bk_large_limits limits;
    if (!large_limits(&own, &limits)) return BLK_INVALID;
    return bk_large_open(&own, &limits, large);
}

// The app may have closed its file already.
static blk_result large_reads_nothing(
    // The type is the one of the function of the app. NOLINTNEXTLINE(*-non-const-parameter)
    void *context, uint64_t byte, uint8_t *buffer, uint64_t bytes, uint64_t *read_bytes) {
    (void)context;
    (void)byte;
    (void)buffer;
    (void)bytes;
    *read_bytes = 0;
    return BLK_LARGE_WAITS;
}

// What was edited is written down, as only the snapshot has the text of before. If it cannot be,
// whoever edited has to know it later. False if there is no room to put it back.
static bool large_is_followed(blk_large *large) {
    const blk_large_read read = large->read;
    large->read = large_reads_nothing;
    const blk_result result = bk_large_follow(large, 0);
    large->read = read;
    const bool is_seen = bk_large_window_is_seen(large);
    const bool is_refused = result != BLK_OK && result != BLK_NOTHING_TO_DO;
    if (is_refused && is_seen && large->refused == BLK_OK) large->refused = result;
    BK_ASSERT(is_seen || large->refused != BLK_OK);
    return is_seen;
}

blk_result blk_large_destroy(blk_large *large) {
    if (large == NULL) return BLK_OK;
    if (large->finds > 0) return BLK_BUSY;
    // Only another snapshot of the document may have the memory that it needs.
    if (!large_is_followed(large)) return BLK_BUSY;
    blk_snapshot_release(large->before);
    const blk_result result = blk_document_destroy(large->document);
    if (result != BLK_OK) {
        // It goes on as it was.
        const blk_result taken = blk_snapshot_take(large->document, &large->before);
        BK_ASSERT(taken == BLK_OK);
        return result;
    }
    const blk_allocator allocator = large->allocator;
    bk_app_memory_release(&allocator, large, large->size_bytes);
    return BLK_OK;
}

blk_document *blk_large_document(blk_large *large) {
    BK_ASSERT(large != NULL);
    BK_ASSERT(large->document != NULL);
    return large->document;
}

blk_result blk_large_info_get(const blk_large *large, blk_large_info *info) {
    BK_ASSERT(large != NULL);
    BK_ASSERT(info != NULL);
    const blk_result known = bk_app_large_info_fits(info);
    if (known != BLK_OK) return known;
    const bk_large_sums all = bk_large_pages_before(&large->pages, large->pages.count);
    blk_document_info document = {.size = sizeof(document)};
    const blk_result read = blk_document_info_get(large->document, &document);
    BK_ASSERT(read == BLK_OK);
    blk_large_info own = {
        .newline = large->has_pairs ? BLK_NEWLINE_CRLF : BLK_NEWLINE_LF,
        .bytes = all.bytes,
        .lines = all.breaks + 1U,
        .counted_bytes = all.counted,
        .reserved_bytes = large->size_bytes + document.reserved_bytes,
        .edits = large->edits,
        .edited_bytes_left = (uint64_t)large->store.free_count * BK_LARGE_BLOCK_BYTES,
        .has_mark = large->has_mark ? 1U : 0U,
        .can_undo = large->history.done > 0 ? 1U : 0U,
        .can_redo = large->history.done < large->history.count ? 1U : 0U,
    };
    for (uint32_t slot = 0; slot < large->shown_count; slot += 1) {
        const uint32_t index = large->shown[slot].index;
        const bk_large_page *page = bk_large_pages_at(&large->pages, index);
        if (slot == 0) own.window_start = bk_large_pages_before(&large->pages, index).bytes;
        own.window_end = bk_large_pages_before(&large->pages, index + 1U).bytes;
        if (bk_large_page_is(page, BK_LARGE_INVALID)) own.has_invalid = 1U;
        if (bk_large_page_is(page, BK_LARGE_MIXED)) own.newline_mixed = 1U;
    }
    bk_app_large_info_write(info, &own);
    return BLK_OK;
}

// Moving ------------------------------------------------------------------------------------------

// The text around a part of the document, whose start is answered. What cannot be read now comes
// later, when the app says what it shows.
static uint64_t large_widened(blk_large *large, uint64_t place, uint64_t end) {
    int64_t moved = 0;
    (void)bk_large_window_widen(large, place, end, &moved);
    const uint64_t now = (uint64_t)((int64_t)place + moved);
    BK_ASSERT(now <= bk_large_window_start(large, large->shown_count));
    return now;
}

blk_result blk_large_show(blk_large *large, uint64_t byte, uint64_t *place) {
    BK_ASSERT(large != NULL);
    BK_ASSERT(place != NULL);
    blk_result result = bk_large_follow_ready(large);
    if (result == BLK_OK) result = bk_large_head(large);
    if (result != BLK_OK) return result;
    if (byte > bk_large_pages_before(&large->pages, large->pages.count).bytes) return BLK_INVALID;
    // Reading a page may move where it starts, by some bytes, and then the byte is of another one.
    for (uint32_t tries = 0; tries < 4; tries += 1) {
        uint64_t start = 0;
        const uint32_t index = bk_large_pages_find(&large->pages, byte, &start);
        result = bk_large_window_show(large, index);
        if (result != BLK_OK) return result;
        if (bk_large_pages_find(&large->pages, byte, &start) != index) continue;
        const uint32_t slot = bk_large_window_find(large, index);
        uint32_t text_at = 0;
        const bk_large_placed page = bk_large_placed_of(large, slot);
        result = bk_large_place_text(large, &page, (uint32_t)(byte - start), &text_at);
        if (result != BLK_OK) return result;
        const uint64_t found = (uint64_t)page.start + text_at;
        *place = large_widened(large, found, found);
        return BLK_OK;
    }
    BK_ASSERT(false);
    return BLK_INVALID;
}

blk_result blk_large_show_line(blk_large *large, uint64_t line, uint64_t *place) {
    BK_ASSERT(large != NULL);
    BK_ASSERT(place != NULL);
    if (line == 0) return blk_large_show(large, 0, place);
    const blk_result ready = bk_large_follow_ready(large);
    if (ready != BLK_OK) return ready;
    uint32_t index = 0;
    uint64_t before = 0;
    if (!bk_large_pages_find_line(&large->pages, line, &index, &before)) {
        const bk_large_sums all = bk_large_pages_before(&large->pages, large->pages.count);
        return all.unknown > 0 ? BLK_LARGE_NOT_COUNTED : BLK_INVALID;
    }
    const blk_result result = bk_large_window_show(large, index);
    if (result != BLK_OK) return result;
    const uint32_t start = bk_large_window_start(large, bk_large_window_find(large, index));
    const uint64_t shown = bk_large_place_line(blk_document_text(large->document), start) +
                           (line - before);
    uint64_t line_start = 0;
    uint64_t line_end = 0;
    const blk_result found = blk_text_line(
        blk_document_text(large->document), shown, &line_start, &line_end);
    BK_ASSERT(found == BLK_OK);
    *place = large_widened(large, line_start, line_start);
    return BLK_OK;
}

blk_result blk_large_slide(blk_large *large, uint64_t *start, uint64_t *end) {
    BK_ASSERT(large != NULL);
    BK_ASSERT(start != NULL);
    BK_ASSERT(end != NULL);
    const blk_result ready = bk_large_follow_ready(large);
    if (ready != BLK_OK) return ready;
    if (large->shown_count == 0 || *start > *end) return BLK_INVALID;
    if (*end > bk_large_window_start(large, large->shown_count)) return BLK_INVALID;
    int64_t moved = 0;
    const blk_result result = bk_large_window_widen(large, *start, *end, &moved);
    *start = (uint64_t)((int64_t)*start + moved);
    *end = (uint64_t)((int64_t)*end + moved);
    return result;
}

blk_result blk_large_place(blk_large *large, uint64_t place, blk_large_place_info *info) {
    BK_ASSERT(large != NULL);
    BK_ASSERT(info != NULL);
    blk_result result = bk_app_large_place_info_fits(info);
    if (result == BLK_OK) result = bk_large_follow_ready(large);
    if (result != BLK_OK) return result;
    blk_place inside = {.byte = 0};
    if (large->shown_count == 0) return BLK_INVALID;
    result = blk_text_place(blk_document_text(large->document), place, &inside);
    if (result != BLK_OK) return result;
    uint32_t start = 0;
    const uint32_t slot = bk_large_window_slot(large, place, &start);
    uint32_t raw_at = 0;
    const bk_large_placed shown = bk_large_placed_of(large, slot);
    result = bk_large_place_raw(large, &shown, (uint32_t)place - start, &raw_at);
    if (result != BLK_OK) return result;
    const bk_large_sums page = bk_large_pages_before(&large->pages, large->shown[slot].index);
    const bk_large_sums first = bk_large_pages_before(&large->pages, large->shown[0].index);
    const bool is_line_known = first.unknown == 0;
    const blk_large_place_info own = {
        .is_line_known = is_line_known ? 1U : 0U,
        .byte = page.bytes + raw_at,
        .line = inside.line + (is_line_known ? first.breaks : 0U),
    };
    bk_app_large_place_info_write(info, &own);
    return BLK_OK;
}

// Edits -------------------------------------------------------------------------------------------

blk_result blk_large_edited(blk_large *large, uint32_t flags) {
    BK_ASSERT(large != NULL);
    if ((flags & ~BLK_LARGE_CONTINUES) != 0) return BLK_UNSUPPORTED;
    return bk_large_follow(large, flags == 0 ? 0U : BK_LARGE_FOLLOW_CONTINUES);
}

blk_result blk_large_undo(blk_large *large, uint32_t is_redo, blk_large_undone *undone) {
    BK_ASSERT(large != NULL);
    BK_ASSERT(undone != NULL);
    blk_result result = bk_app_large_undone_fits(undone);
    if (result == BLK_OK) result = bk_large_follow_ready(large);
    if (result != BLK_OK) return result;
    bk_large_undone inside = {.start = 0};
    result = bk_large_undo(large, is_redo != 0, &inside);
    if (result != BLK_OK) return result;
    const uint64_t place = large_widened(large, inside.start, inside.end);
    const blk_large_undone own = {
        .is_more = inside.is_more ? 1U : 0U,
        .start = place,
        .end = place + (inside.end - inside.start),
    };
    bk_app_large_undone_write(undone, &own);
    return BLK_OK;
}

blk_result blk_large_erase(blk_large *large, blk_large_erased *erased) {
    BK_ASSERT(large != NULL);
    BK_ASSERT(erased != NULL);
    blk_large_erased own;
    blk_result result = bk_app_large_erased_read(&own, erased);
    if (result == BLK_OK) result = bk_large_follow_ready(large);
    if (result == BLK_OK) result = bk_large_head(large);
    if (result != BLK_OK) return result;
    const uint64_t bytes = bk_large_pages_before(&large->pages, large->pages.count).bytes;
    if (own.start > own.end || own.end > bytes) return BLK_INVALID;
    bk_large_erased inside = {
        .start = own.start, .end = own.end, .has_changed = own.has_changed != 0};
    for (uint32_t part = 0; result == BLK_OK && part < ERASE_PARTS; part += 1) {
        result = bk_large_erase(large, &inside);
    }
    own.start = inside.start;
    own.end = inside.end;
    own.has_changed = inside.has_changed ? 1U : 0U;
    bk_app_large_erased_write(erased, &own);
    return result;
}

// Saving ------------------------------------------------------------------------------------------

blk_result blk_large_copy(
    blk_large *large, uint64_t byte, uint8_t *buffer, uint64_t bytes, uint64_t *copied) {
    BK_ASSERT(large != NULL);
    BK_ASSERT(buffer != NULL || bytes == 0);
    BK_ASSERT(copied != NULL);
    blk_result result = bk_large_follow_ready(large);
    if (result == BLK_OK) result = bk_large_head(large);
    if (result != BLK_OK) return result;
    if (byte > bk_large_pages_before(&large->pages, large->pages.count).bytes) return BLK_INVALID;
    return bk_large_copy(large, byte, buffer, bytes, copied);
}

blk_result blk_large_saved(blk_large *large, uint64_t edits) {
    BK_ASSERT(large != NULL);
    const blk_result ready = bk_large_follow_ready(large);
    if (ready != BLK_OK) return ready;
    if (large->edits != edits) return BLK_LARGE_CHANGED;
    bk_large_saved(large);
    return BLK_OK;
}

blk_result blk_large_file_set(blk_large *large, uint64_t file_bytes, uint32_t flags) {
    BK_ASSERT(large != NULL);
    if ((flags & ~BLK_LARGE_IS_REPLACED) != 0) return BLK_UNSUPPORTED;
    if (file_bytes > UINT64_MAX / 2U) return BLK_INVALID;
    const bool is_replaced = flags != 0 || file_bytes < large->file_bytes;
    if (is_replaced && large->is_emptied) {
        // The pages of before cannot be read any more, and nothing else was left to do.
        const blk_result emptied = bk_large_window_empty(large);
        if (emptied != BLK_OK) return emptied;
        large->refused = BLK_OK;
        large->is_emptied = false;
    }
    const blk_result ready = bk_large_follow_ready(large);
    if (ready != BLK_OK) return ready;
    if (is_replaced) return bk_large_replace(large, file_bytes);
    if (file_bytes == large->file_bytes) return BLK_NOTHING_TO_DO;
    return bk_large_grow(large, file_bytes);
}

// Counting ----------------------------------------------------------------------------------------

blk_result blk_large_ask(const blk_large *large, uint64_t after, blk_large_page *page) {
    BK_ASSERT(large != NULL);
    BK_ASSERT(page != NULL);
    const blk_result known = bk_app_large_page_fits(page);
    if (known != BLK_OK) return known;
    const uint64_t number_after = after >> ORDER_BITS;
    if (number_after >= BK_LARGE_NUMBERS_MAX) return BLK_NOTHING_TO_DO;
    const uint64_t first = (uint64_t)bk_large_pages_from(&large->pages, (uint32_t)number_after) +
                           (after & UINT32_MAX);
    if (first >= large->pages.count) return BLK_NOTHING_TO_DO;
    const uint32_t index = bk_large_pages_unknown_from(&large->pages, (uint32_t)first);
    if (index == large->pages.count) return BLK_NOTHING_TO_DO;
    const uint32_t number = bk_large_page_number(bk_large_pages_at(&large->pages, index));
    const uint32_t order = index - bk_large_pages_from(&large->pages, number);
    const bk_large_question question = bk_large_question_of(large, index);
    const blk_large_page own = {
        .flags = (question.is_settled ? PAGE_IS_SETTLED : 0U) |
                 (question.is_end_settled ? PAGE_END_IS_SETTLED : 0U),
        .number = number,
        .age = large->file_age,
        .from = question.from,
        .to = question.to,
        .read_from = question.read_from,
        .read_to = question.read_to,
        .next = ((uint64_t)number << ORDER_BITS) + order + 1U,
    };
    bk_app_large_page_write(page, &own);
    return BLK_OK;
}

blk_result blk_large_count(
    const blk_large_page *page, const uint8_t *bytes, blk_large_counts *counts) {
    BK_ASSERT(page != NULL);
    BK_ASSERT(counts != NULL);
    blk_large_page own;
    blk_result known = bk_app_large_page_read(&own, page);
    if (known == BLK_OK) known = bk_app_large_counts_fits(counts);
    if (known != BLK_OK) return known;
    const bool is_in_order = own.read_from <= own.from && own.from <= own.to &&
                             own.to <= own.read_to;
    if (!is_in_order || own.read_to - own.read_from > 4U * (uint64_t)PAGE_BYTES_MAX)
        return BLK_INVALID;
    if (bytes == NULL && own.read_from < own.read_to) return BLK_INVALID;
    const bk_large_question question = {
        .from = own.from,
        .to = own.to,
        .read_from = own.read_from,
        .read_to = own.read_to,
        .is_settled = (own.flags & PAGE_IS_SETTLED) != 0,
        .is_end_settled = (own.flags & PAGE_END_IS_SETTLED) != 0,
    };
    static const uint8_t nothing[1] = {0};
    const bk_large_counted counted = bk_large_count(&question, bytes == NULL ? nothing : bytes);
    const blk_large_counts answer = {
        .lines = counted.breaks,
        .sum = counted.sum,
        .flags = counted.flags,
        .number = own.number,
        .age = own.age,
        .from = counted.from,
        .to = counted.to,
    };
    bk_app_large_counts_write(counts, &answer);
    return BLK_OK;
}

blk_result blk_large_counted(blk_large *large, const blk_large_counts *counts) {
    BK_ASSERT(large != NULL);
    BK_ASSERT(counts != NULL);
    blk_large_counts own;
    const blk_result known = bk_app_large_counts_read(&own, counts);
    if (known != BLK_OK) return known;
    if (own.from > own.to || own.number >= BK_LARGE_NUMBERS_MAX) return BLK_INVALID;
    if (own.lines > own.to - own.from) return BLK_INVALID;
    if (own.age != large->file_age) return BLK_NOTHING_TO_DO;
    const bk_large_counted counted = {
        .from = own.from,
        .to = own.to,
        .breaks = own.lines,
        .sum = own.sum,
        .flags = own.flags,
    };
    // One that was edited and saved may be several with the same number.
    uint32_t index = bk_large_pages_from(&large->pages, own.number);
    while (index < large->pages.count) {
        const bk_large_page *page = bk_large_pages_at(&large->pages, index);
        const uint32_t flags = bk_large_page_flags(page);
        if (bk_large_page_number(page) != own.number) break;
        const bool is_known = (flags & (BK_LARGE_KNOWN | BK_LARGE_EDITED | BK_LARGE_GONE)) != 0;
        if (!is_known && bk_large_learn(large, index, &counted) == BLK_OK) return BLK_OK;
        index += 1;
    }
    return BLK_NOTHING_TO_DO;
}

blk_result blk_large_count_run(blk_large *large, uint32_t pages) {
    BK_ASSERT(large != NULL);
    BK_ASSERT(large->pages.count > 0);
    uint32_t index = 0;
    for (uint32_t done = 0; done < pages; done += 1) {
        index = bk_large_pages_unknown_from(&large->pages, index);
        if (index == large->pages.count) return done == 0 ? BLK_NOTHING_TO_DO : BLK_OK;
        blk_piece raw = {.text = NULL};
        const blk_result result = bk_large_page_read(large, index, &raw);
        if (result != BLK_OK) return done == 0 ? result : BLK_OK;
    }
    return BLK_OK;
}

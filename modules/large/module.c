// The functions of `blinky_large.h`. What an app says is checked here.
#define BLK_UNSTABLE
#include "blinky_large.h"

#include "base/app_memory.h"
#include "base/assert.h"

#include "blinky.h"
#include "large/count.h"
#include "large/open.h"
#include "large/pages.h"
#include "large/places.h"
#include "large/source.h"
#include "large/structs.h"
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
    *limits = (bk_large_limits){
        .page_bytes = page_bytes,
        .window_bytes = window_bytes,
        .pages_max = (uint32_t)pages_max,
        .anchors_max = own->anchors_max,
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

blk_result blk_large_destroy(blk_large *large) {
    if (large == NULL) return BLK_OK;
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
        .has_mark = large->has_mark ? 1U : 0U,
    };
    for (uint32_t slot = 0; slot < large->shown_count; slot += 1) {
        const uint32_t index = large->shown[slot].index;
        const bk_large_page *page = bk_large_pages_at(&large->pages, index);
        if (slot == 0) own.window_start = bk_large_pages_before(&large->pages, index).bytes;
        own.window_end = bk_large_pages_before(&large->pages, index + 1U).bytes;
        if (bk_large_page_is(page, BK_LARGE_INVALID)) own.has_invalid = 1U;
    }
    bk_app_large_info_write(info, &own);
    return BLK_OK;
}

// Moving ------------------------------------------------------------------------------------------

// The text around a place. What cannot be read now comes later, when the app says what it shows.
static uint64_t large_widened(blk_large *large, uint64_t place) {
    int64_t moved = 0;
    (void)bk_large_window_widen(large, place, place, &moved);
    const uint64_t now = (uint64_t)((int64_t)place + moved);
    BK_ASSERT(now <= bk_large_window_start(large, large->shown_count));
    return now;
}

blk_result blk_large_show(blk_large *large, uint64_t byte, uint64_t *place) {
    BK_ASSERT(large != NULL);
    BK_ASSERT(place != NULL);
    blk_result result = bk_large_head(large);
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
        result = bk_large_place_text(large, slot, (uint32_t)(byte - start), &text_at);
        if (result != BLK_OK) return result;
        *place = large_widened(large, (uint64_t)bk_large_window_start(large, slot) + text_at);
        return BLK_OK;
    }
    BK_ASSERT(false);
    return BLK_INVALID;
}

blk_result blk_large_show_line(blk_large *large, uint64_t line, uint64_t *place) {
    BK_ASSERT(large != NULL);
    BK_ASSERT(place != NULL);
    if (line == 0) return blk_large_show(large, 0, place);
    uint32_t index = 0;
    uint64_t before = 0;
    if (!bk_large_pages_find_line(&large->pages, line, &index, &before)) {
        const bk_large_sums all = bk_large_pages_before(&large->pages, large->pages.count);
        return all.unknown > 0 ? BLK_LARGE_NOT_COUNTED : BLK_INVALID;
    }
    const blk_result result = bk_large_window_show(large, index);
    if (result != BLK_OK) return result;
    const uint32_t start = bk_large_window_start(large, bk_large_window_find(large, index));
    const uint64_t shown = bk_large_place_line(large, start) + (line - before);
    uint64_t line_start = 0;
    uint64_t line_end = 0;
    const blk_result found = blk_text_line(
        blk_document_text(large->document), shown, &line_start, &line_end);
    BK_ASSERT(found == BLK_OK);
    *place = large_widened(large, line_start);
    return BLK_OK;
}

blk_result blk_large_slide(blk_large *large, uint64_t *start, uint64_t *end) {
    BK_ASSERT(large != NULL);
    BK_ASSERT(start != NULL);
    BK_ASSERT(end != NULL);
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
    if (result != BLK_OK) return result;
    blk_place inside = {.byte = 0};
    if (large->shown_count == 0) return BLK_INVALID;
    result = blk_text_place(blk_document_text(large->document), place, &inside);
    if (result != BLK_OK) return result;
    uint32_t start = 0;
    const uint32_t slot = bk_large_window_slot(large, place, &start);
    uint32_t raw_at = 0;
    result = bk_large_place_raw(large, slot, (uint32_t)place - start, &raw_at);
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

// Counting ----------------------------------------------------------------------------------------

blk_result blk_large_ask(const blk_large *large, uint64_t after, blk_large_page *page) {
    BK_ASSERT(large != NULL);
    BK_ASSERT(page != NULL);
    const blk_result known = bk_app_large_page_fits(page);
    if (known != BLK_OK) return known;
    if (after >= BK_LARGE_NUMBERS_MAX) return BLK_NOTHING_TO_DO;
    const uint32_t first = bk_large_pages_from(&large->pages, (uint32_t)after);
    const uint32_t index = bk_large_pages_unknown_from(&large->pages, first);
    if (index == large->pages.count) return BLK_NOTHING_TO_DO;
    const uint32_t number = bk_large_page_number(bk_large_pages_at(&large->pages, index));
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
        .next = (uint64_t)number + 1U,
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
    const uint32_t index = bk_large_pages_numbered(&large->pages, own.number);
    if (index == large->pages.count) return BLK_NOTHING_TO_DO;
    const uint32_t flags = bk_large_page_flags(bk_large_pages_at(&large->pages, index));
    if ((flags & (BK_LARGE_KNOWN | BK_LARGE_EDITED | BK_LARGE_GONE)) != 0) return BLK_NOTHING_TO_DO;
    const bk_large_counted counted = {
        .from = own.from,
        .to = own.to,
        .breaks = own.lines,
        .sum = own.sum,
        .flags = own.flags,
    };
    return bk_large_learn(large, index, &counted);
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

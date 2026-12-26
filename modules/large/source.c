#include "large/source.h"

#include "base/assert.h"
#include "blinky.h"
#include "blinky_large.h"
#include "large/count.h"
#include "large/pages.h"
#include "large/store.h"
#include "large/structs.h"

#include <stdbool.h>
#include <stddef.h>
#include <stdint.h>

#define TEXT_FOR_EACH_BYTE 3U // One byte that is no letter is U+FFFD.
#define PAGE_ODD (BK_LARGE_PAIRS | BK_LARGE_MIXED | BK_LARGE_INVALID)

uint32_t bk_large_raw_max(uint32_t page_bytes) {
    BK_ASSERT(page_bytes >= 2U * BK_LARGE_MARGIN_BYTES);
    BK_ASSERT(page_bytes <= UINT32_MAX / 16U);
    // An edited page may be twice as long, and after saving it is one of the file.
    return (2U * page_bytes) + (8U * BK_LARGE_MARGIN_BYTES);
}

uint32_t bk_large_text_max(uint32_t page_bytes) {
    return TEXT_FOR_EACH_BYTE * bk_large_raw_max(page_bytes);
}

bk_large_question bk_large_question_of(const blk_large *large, uint32_t index) {
    const bk_large_page *page = bk_large_pages_at(&large->pages, index);
    BK_ASSERT(!bk_large_page_is(page, BK_LARGE_EDITED));
    bk_large_question question = {
        .from = page->where,
        .to = page->where + bk_large_page_file_bytes(page),
        .is_settled = bk_large_page_is(page, BK_LARGE_SETTLED),
        .is_end_settled = true,
    };
    if (index + 1U < large->pages.count) {
        const bk_large_page *next = bk_large_pages_at(&large->pages, index + 1U);
        question.is_end_settled = bk_large_page_is(next, BK_LARGE_SETTLED);
    }
    const uint64_t left = large->file_bytes - question.to;
    BK_ASSERT(question.to <= large->file_bytes);
    question.read_from = question.from < BK_LARGE_MARGIN_BYTES
                             ? 0
                             : question.from - BK_LARGE_MARGIN_BYTES;
    question.read_to = question.to + (left < BK_LARGE_MARGIN_BYTES ? left : BK_LARGE_MARGIN_BYTES);
    return question;
}

// Whether a place that was counted can be the one of the table.
static bool source_is_near(uint64_t counted, uint64_t known, bool is_settled) {
    if (is_settled) return counted == known;
    return counted >= known && counted - known <= BK_LARGE_MARGIN_BYTES;
}

// The page before one whose start moved gets the bytes, unless it has a text of its own.
static void source_end_set(blk_large *large, uint32_t index, uint32_t more) {
    bk_large_page page = *bk_large_pages_at(&large->pages, index);
    BK_ASSERT(more <= BK_LARGE_MARGIN_BYTES);
    if (bk_large_page_is(&page, BK_LARGE_EDITED)) return;
    BK_ASSERT(more == 0 || !bk_large_page_is(&page, BK_LARGE_KNOWN));
    page.bytes += more;
    bk_large_pages_set(&large->pages, index, &page);
}

static void source_start_set(blk_large *large, uint32_t index, uint64_t where) {
    bk_large_page page = *bk_large_pages_at(&large->pages, index);
    const uint32_t more = (uint32_t)(where - page.where);
    BK_ASSERT(!bk_large_page_is(&page, BK_LARGE_SETTLED));
    BK_ASSERT(more <= page.bytes);
    page.where = where;
    page.bytes -= more;
    bk_large_page_flags_set(&page, bk_large_page_flags(&page) | BK_LARGE_SETTLED);
    bk_large_pages_set(&large->pages, index, &page);
    if (index > 0) source_end_set(large, index - 1U, more);
}

// Whether the file has something between a page and the next one: what was there was deleted, and
// then the file was another one.
static bool source_has_hole(const blk_large *large, uint32_t index) {
    const bk_large_page *page = bk_large_pages_at(&large->pages, index);
    const bk_large_page *next = bk_large_pages_at(&large->pages, index + 1U);
    BK_ASSERT(!bk_large_page_is(page, BK_LARGE_EDITED));
    BK_ASSERT(!bk_large_page_is(next, BK_LARGE_EDITED));
    return page->where + bk_large_page_file_bytes(page) != next->where;
}

// Whether what comes after a page is not what the file has there.
static bool source_is_end_apart(const blk_large *large, uint32_t index) {
    if (index + 1U == large->pages.count) return false;
    const bk_large_page *next = bk_large_pages_at(&large->pages, index + 1U);
    if (bk_large_page_is(next, BK_LARGE_EDITED | BK_LARGE_GONE)) return true;
    return source_has_hole(large, index);
}

// The same for what is before it. A text that somebody edited ends without a `\r`, and so does a
// page with a `\n` of its own after it.
static bool source_is_start_apart(const blk_large *large, uint32_t index) {
    // The first one may be of the middle of the file, if what was before it was deleted for good.
    if (index == 0) return true;
    const bk_large_page *before = bk_large_pages_at(&large->pages, index - 1U);
    if (bk_large_page_is(before, BK_LARGE_EDITED | BK_LARGE_PLUS)) return true;
    return !bk_large_page_is(before, BK_LARGE_GONE) && source_has_hole(large, index - 1U);
}

blk_result bk_large_learn(blk_large *large, uint32_t index, const bk_large_counted *counted) {
    const bk_large_question now = bk_large_question_of(large, index);
    BK_ASSERT(counted->from <= counted->to);
    if (!source_is_near(counted->from, now.from, now.is_settled)) return BLK_NOTHING_TO_DO;
    if (!source_is_near(counted->to, now.to, now.is_end_settled)) return BLK_NOTHING_TO_DO;
    if (!now.is_settled) source_start_set(large, index, counted->from);
    if (!now.is_end_settled) source_start_set(large, index + 1U, counted->to);
    bk_large_page page = *bk_large_pages_at(&large->pages, index);
    BK_ASSERT(bk_large_page_file_bytes(&page) == counted->to - counted->from);
    page.breaks = counted->breaks;
    page.sum = counted->sum;
    uint32_t flags = BK_LARGE_KNOWN | BK_LARGE_SETTLED | (counted->flags & BK_LARGE_OF_BYTES) |
                     (bk_large_page_flags(&page) & BK_LARGE_PLUS);
    if (source_is_start_apart(large, index)) flags &= ~BK_LARGE_AFTER_CR;
    if ((counted->flags & BK_LARGE_ENDS_CR) != 0 && (flags & BK_LARGE_PLUS) == 0 &&
        source_is_end_apart(large, index)) {
        flags |= BK_LARGE_PLUS;
        page.bytes += 1U;
    }
    bk_large_page_flags_set(&page, flags);
    bk_large_pages_set(&large->pages, index, &page);
    if (bk_large_page_number(&page) == 0) {
        // If its start was settled, it is not the one of the file, and the mark is known.
        if (!now.is_settled) large->has_mark = page.where > 0;
        // Without any line it says nothing, and the file had some before.
        if (counted->breaks > 0) large->has_pairs = (counted->flags & BK_LARGE_MOST_PAIRS) != 0;
    }
    return BLK_OK;
}

static blk_result source_read(blk_large *large, const bk_large_question *question) {
    const uint64_t bytes = question->read_to - question->read_from;
    BK_ASSERT(bytes <= bk_large_raw_max(large->limits.page_bytes));
    if (bytes == 0) return BLK_OK;
    uint64_t got = 0;
    const blk_result result = large->read(
        large->read_context, question->read_from, large->raw, bytes, &got);
    if (result < 0) return result;
    if (result > 0 || got > bytes) return BLK_INVALID;
    return got == bytes ? BLK_OK : BLK_LARGE_CHANGED;
}

blk_result bk_large_page_read(blk_large *large, uint32_t index, blk_piece *raw) {
    BK_ASSERT(raw != NULL);
    const bk_large_question question = bk_large_question_of(large, index);
    const blk_result result = source_read(large, &question);
    if (result != BLK_OK) return result;
    const bk_large_counted counted = bk_large_count(&question, large->raw);
    const bk_large_page *page = bk_large_pages_at(&large->pages, index);
    if (!bk_large_page_is(page, BK_LARGE_KNOWN)) {
        const blk_result learnt = bk_large_learn(large, index, &counted);
        BK_ASSERT(learnt == BLK_OK);
    } else {
        const bool is_same_sum = page->sum == 0 || page->sum == counted.sum;
        if (counted.breaks != page->breaks || !is_same_sum) return BLK_LARGE_CHANGED;
        // One that was edited and saved is read for the first time.
        bk_large_page own = *page;
        own.sum = counted.sum;
        bk_large_pages_set(&large->pages, index, &own);
    }
    BK_ASSERT(counted.from >= question.read_from);
    *raw = (blk_piece){
        .text = &large->raw[counted.from - question.read_from],
        .text_bytes = counted.to - counted.from,
    };
    return BLK_OK;
}

blk_result bk_large_page_text(blk_large *large, uint32_t index, blk_piece *text) {
    BK_ASSERT(text != NULL);
    const bk_large_page *page = bk_large_pages_at(&large->pages, index);
    if (bk_large_page_is(page, BK_LARGE_EDITED)) {
        const uint32_t bytes = bk_large_page_edited_bytes(page);
        BK_ASSERT(bytes <= bk_large_text_max(large->limits.page_bytes));
        bk_large_store_read(&large->store, (uint32_t)page->where, bytes, large->text);
        *text = (blk_piece){.text = large->text, .text_bytes = bytes};
        return BLK_OK;
    }
    blk_piece raw = {.text = NULL};
    const blk_result result = bk_large_page_read(large, index, &raw);
    if (result != BLK_OK) return result;
    if (!bk_large_page_is(bk_large_pages_at(&large->pages, index), PAGE_ODD)) {
        *text = raw;
        return BLK_OK;
    }
    const bk_large_walked all = {.raw = UINT32_MAX, .text = UINT32_MAX};
    const bk_large_walked end = bk_large_text_write(
        raw.text, (uint32_t)raw.text_bytes, all, large->text);
    BK_ASSERT(end.raw == raw.text_bytes);
    BK_ASSERT(end.text <= bk_large_text_max(large->limits.page_bytes));
    *text = (blk_piece){.text = large->text, .text_bytes = end.text};
    return BLK_OK;
}

blk_result bk_large_head(blk_large *large) {
    BK_ASSERT(large->pages.count > 0);
    const uint32_t flags = bk_large_page_flags(bk_large_pages_at(&large->pages, 0));
    if ((flags & (BK_LARGE_KNOWN | BK_LARGE_EDITED | BK_LARGE_GONE)) != 0) return BLK_OK;
    blk_piece raw = {.text = NULL};
    return bk_large_page_read(large, 0, &raw);
}

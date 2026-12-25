#include "large/copy.h"

#include "base/assert.h"
#include "base/memory.h"
#include "blinky.h"
#include "blinky_large.h"
#include "large/count.h"
#include "large/pages.h"
#include "large/source.h"
#include "large/store.h"
#include "large/structs.h"
#include "large/window.h"

#include <stdbool.h>
#include <stddef.h>
#include <stdint.h>

// Where the copy goes. The first `skipped` bytes of the page are not wanted.
typedef struct copy_to {
    uint8_t *buffer;
    uint64_t left;
    uint64_t done;
    uint64_t skipped;
} copy_to;

static void copy_some(copy_to *to, const uint8_t *from, uint64_t bytes) {
    BK_ASSERT(to->done <= to->done + to->left);
    if (to->skipped >= bytes) {
        to->skipped -= bytes;
        return;
    }
    const uint64_t wanted = bytes - to->skipped;
    const uint64_t count = wanted < to->left ? wanted : to->left;
    if (count > 0) bk_memory_copy(&to->buffer[to->done], &from[to->skipped], count);
    to->skipped = 0;
    to->done += count;
    to->left -= count;
}

// The text that somebody edited, with a `\r` before each `\n` if the page has them.
static void copy_edited(blk_large *large, uint32_t index, copy_to *to) {
    const bk_large_page *page = bk_large_pages_at(&large->pages, index);
    const uint32_t bytes = bk_large_page_edited_bytes(page);
    BK_ASSERT(bytes <= bk_large_text_max(large->limits.page_bytes));
    const uint32_t slot = bk_large_window_find(large, index);
    if (slot == large->shown_count) {
        bk_large_store_read(&large->store, (uint32_t)page->where, bytes, large->text);
    } else if (bytes > 0) {
        uint64_t copied = 0;
        const blk_result read = blk_text_read(blk_document_text(large->document),
            bk_large_window_start(large, slot), large->text, bytes, &copied);
        BK_ASSERT(read == BLK_OK);
        BK_ASSERT(copied == bytes);
    }
    if (!bk_large_page_is(page, BK_LARGE_PAIRS)) {
        copy_some(to, large->text, bytes);
        return;
    }
    static const uint8_t pair[2] = {'\r', '\n'};
    uint32_t start = 0;
    for (uint32_t at = 0; at < bytes && to->left > 0; at += 1) {
        if (large->text[at] != '\n') continue;
        copy_some(to, &large->text[start], at - start);
        copy_some(to, pair, sizeof(pair));
        start = at + 1U;
    }
    copy_some(to, &large->text[start], bytes - start);
}

static blk_result copy_page(blk_large *large, uint32_t index, copy_to *to) {
    if (bk_large_page_is(bk_large_pages_at(&large->pages, index), BK_LARGE_EDITED)) {
        copy_edited(large, index, to);
        return BLK_OK;
    }
    blk_piece raw = {.text = NULL};
    const blk_result result = bk_large_page_read(large, index, &raw);
    if (result != BLK_OK) return result;
    copy_some(to, raw.text, raw.text_bytes);
    if (bk_large_page_is(bk_large_pages_at(&large->pages, index), BK_LARGE_PLUS)) {
        static const uint8_t end = '\n';
        copy_some(to, &end, 1);
    }
    return BLK_OK;
}

blk_result bk_large_copy(
    blk_large *large, uint64_t byte, uint8_t *buffer, uint64_t bytes, uint64_t *copied) {
    BK_ASSERT(copied != NULL);
    const uint64_t end = bk_large_pages_before(&large->pages, large->pages.count).bytes;
    BK_ASSERT(byte <= end);
    copy_to to = {.buffer = buffer, .left = bytes < end - byte ? bytes : end - byte};
    *copied = 0;
    while (to.left > 0) {
        uint64_t start = 0;
        const uint32_t index = bk_large_pages_find(&large->pages, byte + to.done, &start);
        const bool is_known = bk_large_page_is(
            bk_large_pages_at(&large->pages, index), BK_LARGE_KNOWN);
        if (!is_known) {
            // It is read twice only this time: where it starts is not known until then.
            blk_piece raw = {.text = NULL};
            const blk_result result = bk_large_page_read(large, index, &raw);
            if (result != BLK_OK) return to.done > 0 ? BLK_OK : result;
            continue;
        }
        to.skipped = byte + to.done - start;
        const blk_result result = copy_page(large, index, &to);
        if (result != BLK_OK) return to.done > 0 ? BLK_OK : result;
        *copied = to.done;
    }
    return BLK_OK;
}

#include "large/gone.h"

#include "base/assert.h"
#include "blinky.h"
#include "blinky_large.h"
#include "large/count.h"
#include "large/pages.h"
#include "large/store.h"
#include "large/window.h"

#include <stdbool.h>
#include <stdint.h>

// What the window may show without them. If nothing else is left, a page with no text.
static blk_result gone_keep(blk_large *large, uint32_t first, uint32_t last, uint32_t *keep) {
    bk_large_pages *pages = &large->pages;
    BK_ASSERT(first <= last);
    *keep = bk_large_pages_live_before(pages, first);
    if (*keep < pages->count) return BLK_OK;
    *keep = bk_large_pages_live_from(pages, last + 1U);
    if (*keep < pages->count) return BLK_OK;
    for (uint32_t index = 0; index < pages->count; index += 1) {
        if (index >= first && index <= last) continue;
        if (bk_large_page_is(bk_large_pages_at(pages, index), BK_LARGE_GONE)) continue;
        *keep = index;
        return BLK_OK;
    }
    const bk_large_page empty = {
        .where = BK_LARGE_BLOCK_NONE,
        .number_and_flags = BK_LARGE_KNOWN | BK_LARGE_SETTLED | BK_LARGE_EDITED |
                            (large->has_pairs ? BK_LARGE_PAIRS : 0U),
    };
    if (!bk_large_pages_add(pages, &empty)) return BLK_LIMIT_REACHED;
    *keep = pages->count - 1U;
    return BLK_OK;
}

static void gone_flag(blk_large *large, uint32_t first, uint32_t last, bool is_gone) {
    BK_ASSERT(last < large->pages.count);
    for (uint32_t index = first; index <= last; index += 1) {
        bk_large_page page = *bk_large_pages_at(&large->pages, index);
        BK_ASSERT(bk_large_page_is(&page, BK_LARGE_GONE) != is_gone);
        bk_large_page_flags_set(&page, bk_large_page_flags(&page) ^ BK_LARGE_GONE);
        bk_large_pages_set(&large->pages, index, &page);
    }
}

blk_result bk_large_gone_set(blk_large *large, uint32_t first, uint32_t last) {
    BK_ASSERT(first <= last);
    BK_ASSERT(bk_large_page_is(bk_large_pages_at(&large->pages, first), BK_LARGE_KNOWN));
    uint32_t keep = 0;
    blk_result result = gone_keep(large, first, last, &keep);
    if (result == BLK_OK) result = bk_large_window_show(large, keep);
    if (result == BLK_OK) result = bk_large_window_only(large, keep, keep);
    if (result != BLK_OK) return result;
    bk_large_pages_break_keep(&large->pages, first);
    gone_flag(large, first, last, true);
    large->edits += 1U;
    return BLK_OK;
}

blk_result bk_large_gone_unset(blk_large *large, uint32_t first, uint32_t last) {
    BK_ASSERT(first <= last);
    gone_flag(large, first, last, false);
    // None of them is in the window, so it goes there whole and nothing is left between its pages.
    const uint32_t live = bk_large_pages_live_from(&large->pages, first);
    const blk_result result = bk_large_window_show(large, live <= last ? live : first);
    if (result != BLK_OK) {
        gone_flag(large, first, last, true);
        return result;
    }
    large->edits += 1U;
    return BLK_OK;
}

// The functions of `blinky_large.h` that find and replace.
#define BLK_UNSTABLE
#include "blinky_large.h"

#include "base/assert.h"
#include "base/utf8.h"

#include "blinky.h"
#include "large/find.h"
#include "large/follow.h"
#include "large/pages.h"
#include "large/parts.h"
#include "large/source.h"
#include "large/structs.h"

#include <stdbool.h>
#include <stddef.h>
#include <stdint.h>

#define PAGES_USUAL_AT_ONCE 16U

blk_result blk_large_find_create(blk_large *large, blk_large_find **find) {
    BK_ASSERT(large != NULL);
    BK_ASSERT(find != NULL);
    return bk_large_parts_open(large, find);
}

blk_result blk_large_find_destroy(blk_large_find *find) {
    if (find == NULL) return BLK_OK;
    BK_ASSERT(find->large != NULL);
    return bk_large_parts_close(find);
}

// What the app asks for.
static blk_result found_wanted(const blk_large_find *find, const blk_large_find_options *given,
    blk_large_find_options *own, bk_large_wanted *wanted) {
    blk_result result = bk_app_large_find_options_read(own, given);
    if (result != BLK_OK) return result;
    if ((own->flags & ~(BLK_LARGE_FIND_IGNORES_CASE | BLK_LARGE_FIND_BACK)) != 0) {
        return BLK_UNSUPPORTED;
    }
    if (own->reserved != 0) return BLK_UNSUPPORTED;
    if (own->pattern == NULL || own->pattern_bytes == 0) return BLK_INVALID;
    if (own->pattern_bytes > BK_LARGE_PATTERN_MAX) return BLK_LIMIT_REACHED;
    if (own->separators_bytes > BK_LARGE_PATTERN_MAX) return BLK_LIMIT_REACHED;
    if (own->pages == 0) own->pages = PAGES_USUAL_AT_ONCE;
    *wanted = (bk_large_wanted){
        .pattern = own->pattern,
        .separators = own->separators,
        .pattern_bytes = (uint32_t)own->pattern_bytes,
        .separators_bytes = (uint32_t)own->separators_bytes,
        .ignores_case = (own->flags & BLK_LARGE_FIND_IGNORES_CASE) != 0,
    };
    return bk_large_wanted_check(find, wanted);
}

static blk_result found_ready(const blk_large_find *find) {
    const blk_result result = bk_large_follow_ready(find->large);
    return result == BLK_OK ? bk_large_head(find->large) : result;
}

static uint64_t found_file_end(const blk_large_find *find) {
    const bk_large_pages *pages = &find->large->pages;
    return bk_large_pages_before(pages, pages->count).bytes;
}

blk_result blk_large_find_next(
    blk_large_find *find, const blk_large_find_options *options, blk_large_found *found) {
    BK_ASSERT(find != NULL);
    BK_ASSERT(options != NULL);
    BK_ASSERT(found != NULL);
    blk_large_find_options own;
    bk_large_wanted wanted;
    blk_result result = bk_app_large_found_fits(found);
    if (result == BLK_OK) result = found_wanted(find, options, &own, &wanted);
    if (result != BLK_OK) return result;
    result = found_ready(find);
    if (result == BLK_OK && own.from > found_file_end(find)) return BLK_INVALID;
    const bool is_back = (own.flags & BLK_LARGE_FIND_BACK) != 0;
    bk_large_match match = {.is_found = false};
    uint64_t from = own.from;
    for (uint32_t page = 0; result == BLK_OK && page < own.pages && !match.is_found; page += 1) {
        result = is_back ? bk_large_find_before(find, &wanted, &from, &match)
                         : bk_large_find_next(find, &wanted, &from, &match);
    }
    blk_large_found answer = {.next = from};
    if (match.is_found) {
        answer.text_bytes = match.text_bytes;
        answer.start = match.start;
        answer.end = match.end;
        answer.next = is_back ? match.start : match.end;
    }
    bk_app_large_found_write(found, &answer);
    return result;
}

static bool found_is_text(const uint8_t *text, uint64_t bytes) {
    if (bytes > UINT32_MAX) return false;
    for (uint64_t at = 0; at < bytes; at += 1) {
        if (text[at] == '\r') return false;
    }
    return bk_utf8_is_valid(text, (uint32_t)bytes);
}

blk_result blk_large_replace(blk_large_find *find, const blk_large_find_options *options,
    const uint8_t *text, uint64_t text_bytes, blk_large_replaced *replaced) {
    BK_ASSERT(find != NULL);
    BK_ASSERT(options != NULL);
    BK_ASSERT(replaced != NULL);
    blk_large_find_options own;
    blk_large_replaced now;
    bk_large_wanted wanted;
    blk_result result = bk_app_large_replaced_read(&now, replaced);
    if (result == BLK_OK) result = found_wanted(find, options, &own, &wanted);
    if (result != BLK_OK) return result;
    if ((own.flags & BLK_LARGE_FIND_BACK) != 0) return BLK_INVALID;
    if (text == NULL && text_bytes > 0) return BLK_INVALID;
    if (text_bytes > find->large->limits.window_bytes) return BLK_LIMIT_REACHED;
    if (!found_is_text(text, text_bytes)) return BLK_INVALID;
    result = found_ready(find);
    if (result != BLK_OK) return result;
    if (now.next > found_file_end(find)) return BLK_INVALID;
    const blk_piece piece = {.text = text, .text_bytes = text_bytes};
    bk_large_replaced inside = {.next = now.next,
        .count = now.count,
        .skipped = now.skipped,
        .has_changed = now.has_changed != 0};
    for (uint32_t page = 0; page < own.pages; page += 1) {
        result = bk_large_find_replace(find, &wanted, piece, &inside);
        if (result != BLK_OK) break;
    }
    now.next = inside.next;
    now.count = inside.count;
    now.skipped = inside.skipped;
    now.has_changed = inside.has_changed ? 1U : 0U;
    bk_app_large_replaced_write(replaced, &now);
    return result;
}

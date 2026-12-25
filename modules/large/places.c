#include "large/places.h"

#include "base/assert.h"
#include "blinky.h"
#include "blinky_large.h"
#include "large/count.h"
#include "large/pages.h"
#include "large/source.h"
#include "large/structs.h"
#include "large/window.h"

#include <stdbool.h>
#include <stddef.h>
#include <stdint.h>

#define LETTER_BYTES_MAX 4U

bk_large_placed bk_large_placed_of(const blk_large *large, uint32_t slot) {
    BK_ASSERT(slot < large->shown_count);
    return (bk_large_placed){
        .text = blk_document_text(large->document),
        .index = large->shown[slot].index,
        .start = bk_large_window_start(large, slot),
        .text_bytes = large->shown[slot].text_bytes,
    };
}

blk_place bk_large_place_letter(const blk_text *text, uint32_t place) {
    blk_place found = {.byte = 0};
    for (uint32_t back = 0; back < LETTER_BYTES_MAX && back <= place; back += 1) {
        if (blk_text_place(text, place - back, &found) == BLK_OK) return found;
    }
    BK_ASSERT(found.byte == 0);
    return found;
}

uint32_t bk_large_place_line(const blk_text *text, uint32_t place) {
    return (uint32_t)bk_large_place_letter(text, place).line;
}

// Whether the bytes of a page are not the ones of its text with a `\r` before each `\n`, or
// without any.
static bool places_are_odd(uint32_t flags) {
    if ((flags & BK_LARGE_EDITED) != 0) return false;
    return (flags & (BK_LARGE_MIXED | BK_LARGE_INVALID)) != 0;
}

static blk_result places_walk(
    blk_large *large, const bk_large_placed *page, bk_large_walked max, bk_large_walked *at) {
    blk_piece raw = {.text = NULL};
    const blk_result result = bk_large_page_read(large, page->index, &raw);
    if (result != BLK_OK) return result;
    *at = bk_large_text_write(raw.text, (uint32_t)raw.text_bytes, max, NULL);
    BK_ASSERT(at->text <= page->text_bytes);
    return BLK_OK;
}

// How many bytes there are before a place of a page that is not odd.
static uint32_t places_raw(const bk_large_placed *page, uint32_t flags, uint32_t text_at) {
    BK_ASSERT(text_at <= page->text_bytes);
    uint32_t raw_at = text_at;
    if ((flags & BK_LARGE_PAIRS) != 0) {
        raw_at += bk_large_place_line(page->text, page->start + text_at) -
                  bk_large_place_line(page->text, page->start);
    }
    return raw_at;
}

blk_result bk_large_place_raw(
    blk_large *large, const bk_large_placed *page, uint32_t text_at, uint32_t *raw_at) {
    BK_ASSERT(raw_at != NULL);
    const uint32_t flags = bk_large_page_flags(bk_large_pages_at(&large->pages, page->index));
    if (text_at == page->text_bytes) {
        *raw_at = bk_large_pages_at(&large->pages, page->index)->bytes;
        return BLK_OK;
    }
    // Both ends of a page are known without reading it.
    if (text_at == 0) {
        *raw_at = 0;
        return BLK_OK;
    }
    if (!places_are_odd(flags)) {
        *raw_at = places_raw(page, flags, text_at);
        return BLK_OK;
    }
    bk_large_walked at = {.raw = 0};
    const bk_large_walked max = {.raw = UINT32_MAX, .text = text_at};
    const blk_result result = places_walk(large, page, max, &at);
    *raw_at = at.raw;
    return result;
}

blk_result bk_large_place_text(
    blk_large *large, const bk_large_placed *page, uint32_t raw_at, uint32_t *text_at) {
    BK_ASSERT(text_at != NULL);
    const uint32_t flags = bk_large_page_flags(bk_large_pages_at(&large->pages, page->index));
    const uint32_t start = page->start;
    if (places_are_odd(flags)) {
        bk_large_walked at = {.raw = 0};
        const bk_large_walked max = {.raw = raw_at, .text = UINT32_MAX};
        const blk_result result = places_walk(large, page, max, &at);
        if (result != BLK_OK) return result;
        // Inside of a letter it stops after it.
        const uint32_t inside = at.raw > raw_at ? 1U : 0U;
        *text_at = (uint32_t)bk_large_place_letter(page->text, start + at.text - inside).byte -
                   start;
        return BLK_OK;
    }
    // The last place that has no more bytes before it than those.
    uint32_t low = 0;
    uint32_t high = page->text_bytes;
    while (low < high) {
        const uint32_t middle = high - ((high - low) / 2U);
        if (places_raw(page, flags, middle) <= raw_at) {
            low = middle;
        } else {
            high = middle - 1U;
        }
    }
    *text_at = (uint32_t)bk_large_place_letter(page->text, start + low).byte - start;
    BK_ASSERT(*text_at <= page->text_bytes);
    return BLK_OK;
}

uint64_t bk_large_place_end_byte(blk_large *large, uint32_t place) {
    uint32_t slot = 0;
    bk_large_placed placed = bk_large_placed_of(large, slot);
    while (place - placed.start > placed.text_bytes) {
        slot += 1;
        placed = bk_large_placed_of(large, slot);
    }
    uint32_t raw_at = 0;
    const blk_result result = bk_large_place_raw(large, &placed, place - placed.start, &raw_at);
    BK_ASSERT(result == BLK_OK);
    return bk_large_pages_before(&large->pages, placed.index).bytes + raw_at;
}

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

static uint32_t places_flags(const blk_large *large, uint32_t slot) {
    BK_ASSERT(slot < large->shown_count);
    return bk_large_page_flags(bk_large_pages_at(&large->pages, large->shown[slot].index));
}

// The start of the letter that has a place, with all that is known of it.
static blk_place places_letter(const blk_large *large, uint32_t place) {
    const blk_text *text = blk_document_text(large->document);
    blk_place found = {.byte = 0};
    for (uint32_t back = 0; back < LETTER_BYTES_MAX && back <= place; back += 1) {
        if (blk_text_place(text, place - back, &found) == BLK_OK) return found;
    }
    BK_ASSERT(found.byte == 0);
    return found;
}

uint32_t bk_large_place_line(const blk_large *large, uint32_t place) {
    return (uint32_t)places_letter(large, place).line;
}

// Whether the bytes of a page are not the ones of its text with a `\r` before each `\n`, or
// without any.
static bool places_are_odd(uint32_t flags) {
    if ((flags & BK_LARGE_EDITED) != 0) return false;
    return (flags & (BK_LARGE_MIXED | BK_LARGE_INVALID)) != 0;
}

static blk_result places_walk(
    blk_large *large, uint32_t slot, bk_large_walked max, bk_large_walked *at) {
    blk_piece raw = {.text = NULL};
    const blk_result result = bk_large_page_read(large, large->shown[slot].index, &raw);
    if (result != BLK_OK) return result;
    *at = bk_large_text_write(raw.text, (uint32_t)raw.text_bytes, max, NULL);
    BK_ASSERT(at->text <= large->shown[slot].text_bytes);
    return BLK_OK;
}

// How many bytes there are before a place of a page that is not odd.
static uint32_t places_raw(
    const blk_large *large, uint32_t slot, uint32_t flags, uint32_t text_at) {
    const uint32_t start = bk_large_window_start(large, slot);
    BK_ASSERT(text_at <= large->shown[slot].text_bytes);
    const bool has_more = (flags & BK_LARGE_EDITED) != 0 && (flags & BK_LARGE_AFTER_CR) != 0;
    uint32_t raw_at = text_at + (has_more ? 1U : 0U);
    if ((flags & BK_LARGE_PAIRS) != 0) {
        raw_at += bk_large_place_line(large, start + text_at) - bk_large_place_line(large, start);
    }
    return raw_at;
}

blk_result bk_large_place_raw(blk_large *large, uint32_t slot, uint32_t text_at, uint32_t *raw_at) {
    BK_ASSERT(raw_at != NULL);
    const uint32_t flags = places_flags(large, slot);
    if (!places_are_odd(flags)) {
        *raw_at = places_raw(large, slot, flags, text_at);
        return BLK_OK;
    }
    bk_large_walked at = {.raw = 0};
    const bk_large_walked max = {.raw = UINT32_MAX, .text = text_at};
    const blk_result result = places_walk(large, slot, max, &at);
    *raw_at = at.raw;
    return result;
}

blk_result bk_large_place_text(
    blk_large *large, uint32_t slot, uint32_t raw_at, uint32_t *text_at) {
    BK_ASSERT(text_at != NULL);
    const uint32_t flags = places_flags(large, slot);
    const uint32_t start = bk_large_window_start(large, slot);
    if (places_are_odd(flags)) {
        bk_large_walked at = {.raw = 0};
        const bk_large_walked max = {.raw = raw_at, .text = UINT32_MAX};
        const blk_result result = places_walk(large, slot, max, &at);
        if (result != BLK_OK) return result;
        // Inside of a letter it stops after it.
        const uint32_t inside = at.raw > raw_at ? 1U : 0U;
        *text_at = (uint32_t)places_letter(large, start + at.text - inside).byte - start;
        return BLK_OK;
    }
    // The last place that has no more bytes before it than those.
    uint32_t low = 0;
    uint32_t high = large->shown[slot].text_bytes;
    while (low < high) {
        const uint32_t middle = high - ((high - low) / 2U);
        if (places_raw(large, slot, flags, middle) <= raw_at) {
            low = middle;
        } else {
            high = middle - 1U;
        }
    }
    *text_at = (uint32_t)places_letter(large, start + low).byte - start;
    BK_ASSERT(*text_at <= large->shown[slot].text_bytes);
    return BLK_OK;
}

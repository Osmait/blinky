#include "view/widths.h"

#include "base/arena.h"
#include "base/assert.h"
#include "base/grapheme.h"
#include "base/memory.h"
#include "base/result.h"
#include "base/utf8.h"
#include "view/wrapping.h"

#include <stdalign.h>
#include <stdbool.h>
#include <stddef.h>
#include <stdint.h>

#define LOW_LETTERS 128U
#define PLAIN_FIRST 0x21U // The space is not one of them.
#define PLAIN_LAST 0x7EU
#define PLAIN_COUNT (PLAIN_LAST - PLAIN_FIRST + 1U)

bk_widths bk_widths_create(bk_arena *arena, uint32_t letters_max) {
    BK_ASSERT(letters_max > 0);
    BK_ASSERT(letters_max <= BK_WIDTHS_MAX);
    uint32_t table_count = 4;
    while (table_count < letters_max * 2U) table_count *= 2U;
    bk_widths widths = {
        .letters = bk_arena_take(
            arena, (uint64_t)sizeof(bk_letter_width) * letters_max, alignof(bk_letter_width)),
        .table = bk_arena_take(arena, (uint64_t)sizeof(uint32_t) * table_count, alignof(uint32_t)),
        .low = bk_arena_take(
            arena, sizeof(uint32_t) * LOW_LETTERS * (uint64_t)BK_FONTS, alignof(uint32_t)),
        .table_mask = table_count - 1U,
        .letters_max = letters_max,
    };
    if (!bk_arena_is_measuring(arena)) bk_widths_clear(&widths);
    return widths;
}

void bk_widths_clear(bk_widths *widths) {
    BK_ASSERT(widths->table != NULL);
    BK_ASSERT(((widths->table_mask + 1U) & widths->table_mask) == 0);
    bk_memory_zero(widths->table, ((uint64_t)widths->table_mask + 1U) * sizeof(uint32_t));
    bk_memory_zero(widths->low, sizeof(uint32_t) * LOW_LETTERS * (uint64_t)BK_FONTS);
    widths->letters_count = 0;
    widths->missing_count = 0;
    widths->left_out = 0;
    for (uint32_t font = 0; font < BK_FONTS; font += 1) {
        widths->plain_count[font] = 0;
        widths->plain_widest[font] = 0;
    }
}

// How much of a letter is kept: whole code points.
static uint32_t text_kept(const uint8_t *text, uint32_t text_bytes) {
    BK_ASSERT(text != NULL);
    BK_ASSERT(text_bytes > 0);
    if (text_bytes <= BK_WIDTH_TEXT_BYTES) return text_bytes;
    uint32_t bytes = BK_WIDTH_TEXT_BYTES;
    while (bk_utf8_is_tail(text[bytes])) bytes -= 1;
    BK_ASSERT(bytes > 0);
    return bytes;
}

// Where a letter is in the table, or the empty place where it would go.
static uint32_t *letter_slot(
    const bk_widths *widths, bk_font font, const uint8_t *text, uint32_t bytes) {
    BK_ASSERT(font < BK_FONTS);
    BK_ASSERT(bytes <= BK_WIDTH_TEXT_BYTES);
    if (bytes == 1) return &widths->low[((uint32_t)font * LOW_LETTERS) + text[0]];
    uint32_t hash = 2166136261U ^ (uint32_t)font;
    for (uint32_t at = 0; at < bytes; at += 1) hash = (hash ^ text[at]) * 16777619U;
    uint32_t place = (hash ^ (hash >> 15U)) & widths->table_mask;
    // At most half of it is full, so there is always an empty place.
    while (widths->table[place] != 0) {
        const bk_letter_width *letter = &widths->letters[widths->table[place] - 1U];
        const bool is_same = letter->bytes == bytes && letter->font == (uint8_t)font;
        if (is_same && bk_memory_is_equal(letter->text, text, bytes)) break;
        place = (place + 1U) & widths->table_mask;
    }
    return &widths->table[place];
}

// Another letter without a width, or NULL if there is no room.
static bk_letter_width *letter_add(
    bk_widths *widths, uint32_t *slot, bk_font font, const uint8_t *text, uint32_t bytes) {
    BK_ASSERT(*slot == 0);
    BK_ASSERT(widths->letters_count <= widths->letters_max);
    if (widths->letters_count == widths->letters_max) return NULL;
    bk_letter_width *letter = &widths->letters[widths->letters_count];
    *letter = (bk_letter_width){.bytes = (uint8_t)bytes, .font = (uint8_t)font};
    bk_memory_copy(letter->text, text, bytes);
    widths->letters_count += 1;
    widths->missing_count += 1;
    *slot = widths->letters_count;
    return letter;
}

bk_width_state bk_widths_find(
    bk_widths *widths, bk_font font, const uint8_t *text, uint32_t text_bytes, uint32_t *width) {
    BK_ASSERT(width != NULL);
    const uint32_t bytes = text_kept(text, text_bytes);
    uint32_t *slot = letter_slot(widths, font, text, bytes);
    if (*slot == 0) {
        if (letter_add(widths, slot, font, text, bytes) != NULL) return BK_WIDTH_MISSING;
        if (widths->left_out < UINT32_MAX) widths->left_out += 1;
        return BK_WIDTH_LEFT_OUT;
    }
    const bk_letter_width *letter = &widths->letters[*slot - 1U];
    BK_ASSERT(letter->bytes == bytes);
    if (!letter->is_known) return BK_WIDTH_MISSING;
    *width = letter->width;
    return BK_WIDTH_KNOWN;
}

static bool text_is_measured(const uint8_t *text, uint32_t text_bytes) {
    BK_ASSERT(text != NULL || text_bytes == 0);
    if (text_bytes == 0 || !bk_utf8_is_valid(text, text_bytes)) return false;
    // The app gives those widths apart. A space may have an accent over it.
    if (text[0] < ' ' || (text[0] == ' ' && text_bytes == 1)) return false;
    bk_grapheme state = {.last = 0};
    uint32_t at = 0;
    while (at < text_bytes) {
        const bool is_other = bk_grapheme_next(&state, bk_utf8_point(&text[at]));
        if (at > 0 && is_other) return false;
        at += bk_utf8_letter_bytes(&text[at], text_bytes - at);
    }
    BK_ASSERT(at == text_bytes);
    return true;
}

bk_result bk_widths_set(bk_widths *widths, bk_font font, const uint8_t *text, uint32_t text_bytes,
    uint32_t width, bool *is_other) {
    BK_ASSERT(font < BK_FONTS);
    BK_ASSERT(is_other != NULL);
    *is_other = false;
    if (width > BK_WRAPPING_WIDTH_MAX || !text_is_measured(text, text_bytes)) return BK_INVALID;
    const uint32_t bytes = text_kept(text, text_bytes);
    uint32_t *slot = letter_slot(widths, font, text, bytes);
    if (*slot == 0 && letter_add(widths, slot, font, text, bytes) == NULL) return BK_LIMIT_REACHED;
    bk_letter_width *letter = &widths->letters[*slot - 1U];
    *is_other = letter->is_known && letter->width != width;
    if (!letter->is_known) {
        BK_ASSERT(widths->missing_count > 0);
        widths->missing_count -= 1;
        if (bytes == 1 && text[0] <= PLAIN_LAST) widths->plain_count[font] += 1;
    }
    letter->is_known = true;
    letter->width = width;
    if (bytes == 1 && width > widths->plain_widest[font]) widths->plain_widest[font] = width;
    return BK_OK;
}

const bk_letter_width *bk_widths_missing(const bk_widths *widths, const bk_letter_width *last) {
    BK_ASSERT(widths->missing_count <= widths->letters_count);
    if (widths->missing_count == 0) return NULL;
    uint32_t at = last == NULL ? 0 : (uint32_t)(last - widths->letters) + 1U;
    BK_ASSERT(at <= widths->letters_count);
    while (at < widths->letters_count && widths->letters[at].is_known) at += 1;
    return at < widths->letters_count ? &widths->letters[at] : NULL;
}

uint32_t bk_widths_plain_widest(const bk_widths *widths, bk_font font) {
    BK_ASSERT(font < BK_FONTS);
    BK_ASSERT(widths->plain_count[font] <= PLAIN_COUNT);
    return widths->plain_count[font] == PLAIN_COUNT ? widths->plain_widest[font] : 0;
}

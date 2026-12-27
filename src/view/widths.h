// How wide the letters are, as the app measured them with its fonts (D8). The core never asks it in
// the middle of something: it lists the letters that are missing, and the app gives them together.
#pragma once

#include "base/arena.h"
#include "base/assert.h"
#include "base/result.h"

#include <stdbool.h>
#include <stddef.h>
#include <stdint.h>

/// A longer letter, as one with many accents, is as wide as its first ones.
#define BK_WIDTH_TEXT_BYTES 32U

#define BK_WIDTHS_MAX (1U << 20U)

#define BK_WIDTH_UNKNOWN UINT32_MAX

/// A letter is as wide in a line whatever its colour is, but not in bold.
typedef enum bk_font {
    BK_FONT_NORMAL,
    BK_FONT_BOLD,
    BK_FONT_ITALIC,
    BK_FONT_BOLD_ITALIC,
    BK_FONTS,
} bk_font;

/// A letter in a kind of font: one grapheme, with all its code points.
typedef struct bk_letter_width {
    uint8_t text[BK_WIDTH_TEXT_BYTES];
    uint32_t width;
    uint8_t bytes;
    uint8_t font;
    bool is_known;
} bk_letter_width;

typedef enum bk_width_state {
    BK_WIDTH_KNOWN,
    BK_WIDTH_MISSING,  // It is in the list now.
    BK_WIDTH_LEFT_OUT, // There is no room to list it.
} bk_width_state;

typedef struct bk_widths {
    bk_letter_width *letters; // The known ones and the missing ones, as they came.
    uint32_t *table;          // Each letter plus one, or zero.
    uint32_t *low;            // The same for each letter of ASCII in each font.
    uint32_t *plain;          // How wide each of those is, or `BK_WIDTH_UNKNOWN`.
    uint32_t *han;            // One bit for each letter of `bk_widths_han_run`.
    uint32_t han_width;       // How wide the ones with a bit are.
    bool has_han;
    uint64_t left_out; // How many times there was no room.
    uint64_t changes;  // It goes up when a letter that was known may have another width.
    uint32_t table_mask;
    uint32_t letters_count;
    uint32_t letters_max;
    uint32_t missing_count;
    uint32_t plain_count[BK_FONTS];  // The letters of ASCII that can be seen and are known.
    uint32_t plain_widest[BK_FONTS]; // Of those.
} bk_widths;

bk_widths bk_widths_create(bk_arena *arena, uint32_t letters_max);

/// Forgets all of them: another font, or another size.
void bk_widths_clear(bk_widths *widths);

/// `width` is only set if it is known. `text` is valid, and it is not empty.
bk_width_state bk_widths_find(
    bk_widths *widths, bk_font font, const uint8_t *text, uint32_t text_bytes, uint32_t *width);

/// Whether a letter may have a width: it is one that is measured, and it is not too wide.
bool bk_widths_is_good(const uint8_t *text, uint32_t text_bytes, uint32_t width);

/// Lists a letter as a missing one, if nobody knows it. False if there is no room.
bool bk_widths_add(bk_widths *widths, bk_font font, const uint8_t *text, uint32_t text_bytes);

/// Forgets the ones after the first `letters_count`, which are all missing.
void bk_widths_drop(bk_widths *widths, uint32_t letters_count);

/// `is_other` if it had another width before. `BK_INVALID` if it is not one letter that is
/// measured, or it is too wide. `BK_LIMIT_REACHED` if there is no room, which never happens with a
/// missing one.
bk_result bk_widths_set(bk_widths *widths, bk_font font, const uint8_t *text, uint32_t text_bytes,
    uint32_t width, bool *is_other);

/// The missing one that goes after `last`, or the first one after NULL. NULL if there are no more.
const bk_letter_width *bk_widths_missing(const bk_widths *widths, const bk_letter_width *last);

/// The widths of the 128 letters of ASCII, each one alone. The ones that the app does not measure,
/// as a space, are never known here.
const uint32_t *bk_widths_plain(const bk_widths *widths, bk_font font);

/// The letters of Han are many, and in most fonts all of them are as wide. So the ones as wide as
/// the first one that was known are found without looking for each one. It gives how many of them
/// the text starts with, from U+4E00 to U+9FFF and up to `letters_max`, and how wide each one is.
/// The last one is not counted, as something may join with it.
uint32_t bk_widths_han_run(const bk_widths *widths, const uint8_t *text, uint32_t text_bytes,
    uint32_t letters_max, uint32_t *width);

#define BK_WIDTHS_HAN_BYTES 3U

/// Whether a text of two bytes or more starts with a letter of `bk_widths_han_run`.
static inline bool bk_widths_is_han(const uint8_t *text) {
    BK_ASSERT(text != NULL);
    // U+4E00 is E4 B8 80, and U+9FFF is E9 BF BF.
    return text[0] == 0xE4U ? text[1] >= 0xB8U : text[0] > 0xE4U && text[0] <= 0xE9U;
}

/// The widest of the letters of ASCII that can be seen, or zero if some are not known.
uint32_t bk_widths_plain_widest(const bk_widths *widths, bk_font font);

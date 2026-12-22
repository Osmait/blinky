// How wide the letters are, as the app measured them with its fonts (D8). The core never asks it in
// the middle of something: it lists the letters that are missing, and the app gives them together.
#pragma once

#include "base/arena.h"
#include "base/result.h"

#include <stdbool.h>
#include <stdint.h>

/// A longer letter, as one with many accents, is as wide as its first ones.
#define BK_WIDTH_TEXT_BYTES 32U

#define BK_WIDTHS_MAX (1U << 20U)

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
    uint32_t table_mask;
    uint32_t letters_count;
    uint32_t letters_max;
    uint32_t missing_count;
    uint32_t left_out;               // How many times there was no room.
    uint32_t plain_count[BK_FONTS];  // The letters of ASCII that can be seen and are known.
    uint32_t plain_widest[BK_FONTS]; // Of those.
} bk_widths;

bk_widths bk_widths_create(bk_arena *arena, uint32_t letters_max);

/// Forgets all of them: another font, or another size.
void bk_widths_clear(bk_widths *widths);

/// `width` is only set if it is known. `text` is valid, and it is not empty.
bk_width_state bk_widths_find(
    bk_widths *widths, bk_font font, const uint8_t *text, uint32_t text_bytes, uint32_t *width);

/// `is_other` if it had another width before. `BK_INVALID` if it is not one letter that is
/// measured, or it is too wide. `BK_LIMIT_REACHED` if there is no room, which never happens with a
/// missing one.
bk_result bk_widths_set(bk_widths *widths, bk_font font, const uint8_t *text, uint32_t text_bytes,
    uint32_t width, bool *is_other);

/// The missing one that goes after `last`, or the first one after NULL. NULL if there are no more.
const bk_letter_width *bk_widths_missing(const bk_widths *widths, const bk_letter_width *last);

/// The widest of the letters of ASCII that can be seen, or zero if some are not known.
uint32_t bk_widths_plain_widest(const bk_widths *widths, bk_font font);

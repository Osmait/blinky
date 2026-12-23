// The first letters of a text as Monaco sees them: units of UTF-16, and the units of the same text
// in lower case. The fuzzy filter compares the first 128, and looks at one more.
//
// `toLowerCase` may give more units than there were (`İ`), and then the unit `i` of one is not the
// unit `i` of the other. Monaco compares them anyway, so they are kept as they come.
#pragma once

#include "base/assert.h"
#include "rules/names.h"

#include <stdbool.h>
#include <stdint.h>

/// The ones that are compared, as `_maxLen` of Monaco.
#define BK_FUZZY_LETTERS_MAX 128U
/// The ones that are kept: one more, which may be the second half of a letter, or its first one.
#define BK_FUZZY_UNITS_MAX 130U

/// A letter of ASCII in lower case.
static inline uint8_t bk_fuzzy_byte_lower(uint8_t byte) {
    BK_ASSERT(byte < 0x80U);
    const bool is_capital = byte >= 'A' && byte <= 'Z';
    return is_capital ? (uint8_t)(byte + ('a' - 'A')) : byte;
}

typedef struct bk_fuzzy_text {
    uint16_t units[BK_FUZZY_UNITS_MAX];
    uint16_t lower[BK_FUZZY_UNITS_MAX];
    uint32_t count; // More than BK_FUZZY_LETTERS_MAX says only that there are more.
    uint32_t lower_count;
    bool is_ascii;
    bool is_cased_after; // The first letter that counts after the ones that are kept has a case.
} bk_fuzzy_text;

/// Reads a text, which has to be valid UTF-8.
void bk_fuzzy_read(bk_fuzzy_text *text, bk_name from);

/// The same letters with the units `at` and `at + 1` in the other order. It may cut a letter in
/// two, as Monaco does.
void bk_fuzzy_swap(const bk_fuzzy_text *text, uint32_t at, bk_fuzzy_text *swapped);

/// A bit for each letter that a text has in lower case, so that a text whose bits are not all in
/// another one cannot be a part of it. Letters that are not of ASCII share some bits.
uint64_t bk_fuzzy_letters(bk_name from);

/// The same of the letters that are compared from a place on.
uint64_t bk_fuzzy_letters_from(const bk_fuzzy_text *text, uint32_t start);

// Where a grapheme ends: what a person sees as one letter, and the cursor jumps at once. It follows
// the extended graphemes of UAX #29, with the tables of `base/unicode_tables.h`.
//
// Here there is no text. Whoever has it gives one code point after the other.
#pragma once

#include <stdbool.h>
#include <stdint.h>

/// What the rules see in a code point. The tables have these numbers.
typedef enum bk_grapheme_class {
    BK_GRAPHEME_OTHER = 0,
    BK_GRAPHEME_CR = 1,
    BK_GRAPHEME_LF = 2,
    BK_GRAPHEME_CONTROL = 3,
    BK_GRAPHEME_EXTEND = 4,
    BK_GRAPHEME_JOINER = 5,   // The invisible letter that joins emoji.
    BK_GRAPHEME_REGIONAL = 6, // Half of a flag.
    BK_GRAPHEME_PREPEND = 7,
    BK_GRAPHEME_SPACING = 8,
    BK_GRAPHEME_HANGUL_L = 9,
    BK_GRAPHEME_HANGUL_V = 10,
    BK_GRAPHEME_HANGUL_T = 11,
    BK_GRAPHEME_HANGUL_LV = 12,
    BK_GRAPHEME_HANGUL_LVT = 13,
    BK_GRAPHEME_PICTURE = 14,
    BK_GRAPHEME_CONSONANT = 15,    // Of the scripts of India that join consonants.
    BK_GRAPHEME_LINKER = 16,       // Joins what is before to a consonant. It is also an extend.
    BK_GRAPHEME_LINKER_ALONE = 17, // The same, but it is not an extend.
    BK_GRAPHEME_EXTEND_INDIC = 18, // An extend that may go between a linker and a consonant.
    BK_GRAPHEME_CLASSES = 19,
} bk_grapheme_class;

/// What has to be known of the letters before. All zeros is the start of the text.
typedef struct bk_grapheme {
    uint8_t last; // A class, if there is a letter.
    bool has_last;
    bool is_odd_regional; // A flag is half done.
    bool has_linker;      // A consonant would join.
    uint8_t picture;      // How far it is from joining the next picture.
} bk_grapheme;

bk_grapheme_class bk_grapheme_classify(uint32_t point);

/// Takes the next code point. Answers whether a grapheme ended just before it.
bool bk_grapheme_next(bk_grapheme *state, uint32_t point);

/// Whether a code point is only a mark over the letter before it, as U+0301. It is not one what
/// joins emoji, nor a tone of skin.
bool bk_grapheme_is_mark(uint32_t point);

/// Half of a flag. A row of them is cut in pairs from its start.
bool bk_grapheme_is_regional(uint32_t point);

/// Whether two letters in a row are always of two graphemes, whatever there is before them.
bool bk_grapheme_is_apart(uint32_t first, uint32_t second);

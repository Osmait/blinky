// Where a grapheme ends: what a person sees as one letter, and the cursor jumps at once. It follows
// the extended graphemes of UAX #29, with the tables of `base/unicode_tables.h`.
//
// Here there is no text. Whoever has it gives one code point after the other.
#pragma once

#include <stdbool.h>
#include <stdint.h>

/// What the rules see in a code point. The tables have these numbers.
typedef enum blk_grapheme_class {
    BLK_GRAPHEME_OTHER = 0,
    BLK_GRAPHEME_CR = 1,
    BLK_GRAPHEME_LF = 2,
    BLK_GRAPHEME_CONTROL = 3,
    BLK_GRAPHEME_EXTEND = 4,
    BLK_GRAPHEME_JOINER = 5,   // The invisible letter that joins emoji.
    BLK_GRAPHEME_REGIONAL = 6, // Half of a flag.
    BLK_GRAPHEME_PREPEND = 7,
    BLK_GRAPHEME_SPACING = 8,
    BLK_GRAPHEME_HANGUL_L = 9,
    BLK_GRAPHEME_HANGUL_V = 10,
    BLK_GRAPHEME_HANGUL_T = 11,
    BLK_GRAPHEME_HANGUL_LV = 12,
    BLK_GRAPHEME_HANGUL_LVT = 13,
    BLK_GRAPHEME_PICTURE = 14,
    BLK_GRAPHEME_CONSONANT = 15,    // Of the scripts of India that join consonants.
    BLK_GRAPHEME_LINKER = 16,       // Joins what is before to a consonant. It is also an extend.
    BLK_GRAPHEME_LINKER_ALONE = 17, // The same, but it is not an extend.
    BLK_GRAPHEME_EXTEND_INDIC = 18, // An extend that may go between a linker and a consonant.
    BLK_GRAPHEME_CLASSES = 19,
} blk_grapheme_class;

/// What has to be known of the letters before. All zeros is the start of the text.
typedef struct blk_grapheme {
    uint8_t last; // A class, if there is a letter.
    bool has_last;
    bool is_odd_regional; // A flag is half done.
    bool has_linker;      // A consonant would join.
    uint8_t picture;      // How far it is from joining the next picture.
} blk_grapheme;

blk_grapheme_class blk_grapheme_classify(uint32_t point);

/// Takes the next code point. Answers whether a grapheme ended just before it.
bool blk_grapheme_next(blk_grapheme *state, uint32_t point);

/// Whether two letters in a row are always of two graphemes, whatever there is before them.
bool blk_grapheme_is_apart(uint32_t first, uint32_t second);

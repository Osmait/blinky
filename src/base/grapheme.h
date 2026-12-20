// Where a grapheme ends: what a person sees as one letter, and the cursor jumps at once. It follows
// the extended graphemes of UAX #29, with the tables of `base/unicode_tables.h`.
//
// Here there is no text. Whoever has it gives one code point after the other.
#pragma once

#include <stdbool.h>
#include <stdint.h>

/// What the rules see in a code point. The tables have these numbers.
typedef enum ed_grapheme_class {
    ED_GRAPHEME_OTHER = 0,
    ED_GRAPHEME_CR = 1,
    ED_GRAPHEME_LF = 2,
    ED_GRAPHEME_CONTROL = 3,
    ED_GRAPHEME_EXTEND = 4,
    ED_GRAPHEME_JOINER = 5,   // The invisible letter that joins emoji.
    ED_GRAPHEME_REGIONAL = 6, // Half of a flag.
    ED_GRAPHEME_PREPEND = 7,
    ED_GRAPHEME_SPACING = 8,
    ED_GRAPHEME_HANGUL_L = 9,
    ED_GRAPHEME_HANGUL_V = 10,
    ED_GRAPHEME_HANGUL_T = 11,
    ED_GRAPHEME_HANGUL_LV = 12,
    ED_GRAPHEME_HANGUL_LVT = 13,
    ED_GRAPHEME_PICTURE = 14,
    ED_GRAPHEME_CONSONANT = 15,    // Of the scripts of India that join consonants.
    ED_GRAPHEME_LINKER = 16,       // Joins what is before to a consonant. It is also an extend.
    ED_GRAPHEME_LINKER_ALONE = 17, // The same, but it is not an extend.
    ED_GRAPHEME_EXTEND_INDIC = 18, // An extend that may go between a linker and a consonant.
    ED_GRAPHEME_CLASSES = 19,
} ed_grapheme_class;

/// What has to be known of the letters before. All zeros is the start of the text.
typedef struct ed_grapheme {
    uint8_t last; // A class, if there is a letter.
    bool has_last;
    bool is_odd_regional; // A flag is half done.
    bool has_linker;      // A consonant would join.
    uint8_t picture;      // How far it is from joining the next picture.
} ed_grapheme;

ed_grapheme_class ed_grapheme_classify(uint32_t point);

/// Takes the next code point. Answers whether a grapheme ended just before it.
bool ed_grapheme_next(ed_grapheme *state, uint32_t point);

/// Whether two letters in a row are always of two graphemes, whatever there is before them.
bool ed_grapheme_is_apart(uint32_t first, uint32_t second);

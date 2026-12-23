// Where a long line is cut into rows, as `MonospaceLineBreaksComputer` of Monaco does it when it
// starts from nothing. It goes letter by letter and keeps no text, so a line may come in pieces,
// with the text of its hints in the middle, and stop between two of them.
//
// A place is a byte of the line with its hints. A width is in units of the app, as a part of a
// pixel, and the visible width of a place is what there is before it in the whole line, not in its
// row: that is how Monaco counts tabs.
#pragma once

#include "base/result.h"

#include <stdbool.h>
#include <stdint.h>

/// Letters that are not ASCII and have a class. The ones of Monaco are 114.
#define BK_WRAPPING_LETTERS_MAX 512U

/// The widest letter, tab or hint, and the longest visible width of a line.
#define BK_WRAPPING_WIDTH_MAX 0x7FFFFFFFU

/// What a letter allows around it.
typedef enum bk_wrapping_class {
    BK_WRAPPING_NONE,
    BK_WRAPPING_BEFORE,      // A row may start with it, as an open bracket.
    BK_WRAPPING_AFTER,       // A row may end with it, as a space or a comma.
    BK_WRAPPING_IDEOGRAPHIC, // Han and Kana: on both sides.
} bk_wrapping_class;

/// `wordWrapBreakBeforeCharacters` and `wordWrapBreakAfterCharacters`.
typedef struct bk_wrapping_letters {
    uint8_t low[256];                         // The class of the first letters of Unicode.
    uint32_t others[BK_WRAPPING_LETTERS_MAX]; // In order: the letter × 4, and its class.
    uint32_t others_count;
} bk_wrapping_letters;

/// `wrappingIndent`: how far the rows after the first one start.
typedef enum bk_wrapping_indent {
    BK_WRAPPING_INDENT_NONE,
    BK_WRAPPING_INDENT_SAME, // As the line.
    BK_WRAPPING_INDENT_ONE,  // One tab more.
    BK_WRAPPING_INDENT_DEEP, // Two tabs more.
} bk_wrapping_indent;

/// How wide the letters are when all of them have one of three widths.
typedef struct bk_wrapping_widths {
    uint32_t narrow;
    uint32_t wide;    // Of East Asia. An emoji is always two narrow ones.
    uint32_t control; // The ones before the space, which are drawn as something else.
    uint32_t tab_size;
} bk_wrapping_widths;

typedef struct bk_wrapping_options {
    const bk_wrapping_letters *letters;
    uint64_t row_width;      // Of the first row.
    uint64_t start_width;    // Where the others start: `bk_wrapping_start_width`.
    bool is_keeping_words;   // `wordBreak: keepAll`: Han and Kana are as other letters.
    bool is_cutting_escaped; // After a `\n` that is written in the line.
} bk_wrapping_options;

/// A place where a row ends and the next one starts.
typedef struct bk_wrapping_cut {
    uint32_t at;
    uint64_t width; // The visible width before it.
} bk_wrapping_cut;

/// Where a line is. It is copied to go on later from there.
typedef struct bk_wrapping {
    uint64_t visible;     // The visible width of what there was.
    uint64_t width;       // The same with the hints as wide as the app says.
    uint64_t row_end;     // The width where the row is full.
    uint64_t row_visible; // The visible width before the row.
    uint32_t row_start;   // The last cut.
    uint32_t good;        // The last place where the row may end, or zero.
    uint64_t good_visible;
    uint64_t good_width;
    uint32_t last; // The letter before, or zero.
    bk_wrapping_class last_class;
    uint32_t escapes;      // The `\` in a row before the last letter, or up to it.
    bool is_escape_inside; // Something else was before them.
} bk_wrapping;

/// What comes next in a line.
typedef struct bk_wrapping_piece {
    uint32_t at;
    uint32_t point;   // The letter, or zero for a hint that is never cut.
    uint32_t visible; // Its visible width.
    uint32_t width;   // The one that fills the row.
} bk_wrapping_piece;

/// The classes of the letters of two texts of valid UTF-8. One in both allows a row to end with it.
/// `BK_LIMIT_REACHED` if there are too many, and `letters` is of no use then.
bk_result bk_wrapping_letters_set(bk_wrapping_letters *letters, const uint8_t *before,
    uint32_t before_bytes, const uint8_t *after, uint32_t after_bytes);

/// The text that Monaco has for a class, which is BK_WRAPPING_BEFORE or BK_WRAPPING_AFTER.
const uint8_t *bk_wrapping_letters_usual(bk_wrapping_class kind, uint32_t *bytes);

/// What a letter of the line allows.
bk_wrapping_class bk_wrapping_class_of(const bk_wrapping_letters *letters, uint32_t point);

/// How wide a letter is after a visible width, which only a tab looks at.
uint32_t bk_wrapping_letter_width(
    const bk_wrapping_widths *widths, uint32_t point, uint64_t visible);

/// Where the rows after the first one start, for a line whose first blanks are `blanks_width` wide
/// and that has something after them. Zero if no letter would fit there.
uint64_t bk_wrapping_start_width(const bk_wrapping_widths *widths, bk_wrapping_indent indent,
    uint64_t blanks_width, uint64_t row_width);

/// Before the first letter of a line.
bk_wrapping bk_wrapping_begin(const bk_wrapping_options *options);

/// As if a row that is not the first one started at a place, after a visible width.
bk_wrapping bk_wrapping_begin_at(const bk_wrapping_options *options, uint32_t at, uint64_t visible);

/// Adds what comes next, and says whether a row ends before it or earlier. At most one ends each
/// time. The rest of the line is the last row. A hint without letters at the end of a line is not
/// added: nothing comes after it.
bool bk_wrapping_add(bk_wrapping *wrapping, const bk_wrapping_options *options,
    const bk_wrapping_piece *piece, bk_wrapping_cut *cut);

/// Some letters that are together, from a place of the line on, and are as wide as each other.
typedef struct bk_wrapping_run {
    const uint8_t *text;
    uint32_t count;
    uint32_t at;
    uint32_t width; // Of each one.
} bk_wrapping_run;

/// Adds the first ones that fit in the row and are letters of ASCII that can be seen, or spaces,
/// and gives how many. It is the same as adding them one by one, but no row ends in them. None if
/// the line is also cut after what is escaped.
uint32_t bk_wrapping_add_run(
    bk_wrapping *wrapping, const bk_wrapping_options *options, const bk_wrapping_run *run);

/// Some letters of ASCII that are together, each one with its width.
typedef struct bk_wrapping_plain {
    const uint8_t *text;
    const uint32_t *widths; // Of the 128 letters. The run ends before one with `UINT32_MAX`.
    uint32_t space;         // How wide a space is.
    uint32_t count;
    uint32_t at;
} bk_wrapping_plain;

/// As `bk_wrapping_add_run`, for them. The run also ends before the last letter, and before one
/// with something after it that is not of ASCII: it may be an accent.
uint32_t bk_wrapping_add_plain(
    bk_wrapping *wrapping, const bk_wrapping_options *options, const bk_wrapping_plain *run);

/// The bytes of each letter of `bk_wrapping_add_han`.
#define BK_WRAPPING_HAN_BYTES 3U

/// The same for the most common letters of Han, from U+4E00 to U+9FFF. The text ends where a letter
/// does, and `count` is still in letters: the ones that there is room for in the text.
uint32_t bk_wrapping_add_han(
    bk_wrapping *wrapping, const bk_wrapping_options *options, const bk_wrapping_run *run);

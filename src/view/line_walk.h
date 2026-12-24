// Goes over one line, with the text of its hints in the middle, and says where each of its rows
// ends. It keeps no text: a walk is copied to go on later from there, so a very long line can be
// measured in steps, or from the middle.
#pragma once

#include "text/reader.h"
#include "view/hints.h"
#include "view/widths.h"
#include "view/wrapping.h"

#include <stdbool.h>
#include <stdint.h>

/// How the lines of a view wrap.
typedef struct bk_line_rules {
    bk_wrapping_letters letters;
    bk_wrapping_widths widths;
    bk_widths *letter_widths; // The ones of the app, or NULL. Then no letter is cut in two.
    bk_wrapping_indent indent;
    uint64_t row_width; // Zero if lines never wrap.
    bool is_keeping_words;
    bool is_cutting_escaped;
} bk_line_rules;

/// A line, and what is needed to read it. It is valid until the text or the hints change.
typedef struct bk_line_source {
    const bk_line_rules *rules;
    const bk_reader *reader;
    bk_reader_near *near; // Of the reader, or NULL. A walk goes on in the same piece.
    const bk_hints *hints;
    const bk_hint_place *places; // The hints of the line, in order.
    uint32_t places_count;
    uint32_t start; // Bytes of the text. The end is without the line break.
    uint32_t end;
    uint32_t hint_bytes; // Of all its hints.
    bk_wrapping_options wrapping;
} bk_line_source;

typedef struct bk_line_walk {
    bk_wrapping wrapping;
    uint32_t text_at; // The next letter, in the line without hints.
    uint32_t hint;    // The next one.
    uint32_t hint_at; // How much of it is behind.
    uint32_t at;      // The byte of the line with its hints.
    bool is_rough;    // The app did not say how wide some letter is.
    bool has_tabs;    // Something behind may be as wide as what is left to a stop.
} bk_line_walk;

/// The same for who knows where the line is, and what `view/escapes.h` says of it, which is only
/// looked at if the rules cut there.
bk_line_source bk_line_source_at(const bk_line_rules *rules, const bk_reader *reader,
    bk_hints *hints, bk_line_bytes bytes, bool has_escapes);

/// Whether the line has one row for sure. It costs much less than a walk, and most lines have it.
bool bk_line_is_one_row(const bk_line_source *source);

bk_line_walk bk_line_walk_begin(const bk_line_source *source);

/// As if a row started before a letter of the text, and before the hints that are there.
bk_line_walk bk_line_walk_from(const bk_line_source *source, uint32_t text_at, uint64_t visible);

/// The bytes of the letter that starts a text, as a person sees it. If it is all of the text, it
/// may go on after it.
uint32_t bk_line_letter_bytes(const uint8_t *text, uint32_t text_bytes);

/// How wide some letters are from a visible width on, and whether some width is missing.
uint64_t bk_line_text_width(const bk_line_rules *rules, const uint8_t *text, uint32_t text_bytes,
    uint64_t visible, bool *is_rough);

/// The same, for one letter of `bk_line_letter_bytes`: most of them have a width of their own, that
/// is known.
uint64_t bk_line_letter_width(const bk_line_rules *rules, const uint8_t *text, uint32_t text_bytes,
    uint64_t visible, bool *is_rough);

/// Goes to the end of the next row, or false if the line ends before: the rest is the last row. It
/// is also false after `letters_max` letters, and then `is_over` says that there are more.
bool bk_line_walk_next(
    const bk_line_source *source, bk_line_walk *walk, uint32_t letters_max, bk_wrapping_cut *cut);
bool bk_line_walk_is_over(const bk_line_source *source, const bk_line_walk *walk);

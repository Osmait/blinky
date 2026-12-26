// The ranges around a place of the text that a selection goes through as it grows: the part of the
// word, the word, what is inside of each pair of brackets, and so on up to the whole text.
// `provideSelectionRanges` of Monaco.
#pragma once

#include "edit/moves.h"
#include "language/bracket_pairs.h"
#include "rules/language.h"

#include <stdbool.h>
#include <stdint.h>

/// Before the ones with blanks are added. The ones that are farther out are left out.
#define BK_GROW_FOUND_MAX 1024U
/// The room that they need, in ranges: each one may come with two more.
#define BK_GROW_ROOM (4U * BK_GROW_FOUND_MAX)

/// Bytes of the text.
typedef struct bk_grow_range {
    uint32_t start;
    uint32_t end;
} bk_grow_range;

typedef struct bk_grow_options {
    bool has_lines;    // `selectLeadingAndTrailingWhitespace` of `smartSelect`.
    bool has_subwords; // `selectSubwords`.
} bk_grow_options;

typedef struct bk_grow_place {
    const bk_moves *moves; // Of the text.
    bk_spot spot;
    const bk_word *word;        // The one at the place, in its line, or NULL.
    bk_name text;               // Of that line, if there is a word.
    bk_bracket_pairs *pairs;    // Or NULL. They are not looked at if there are `given` ones.
    const bk_grow_range *given; // From the server of the language, in any order.
    uint32_t given_count;
    bk_grow_options options;
} bk_grow_place;

typedef struct bk_grow_ranges {
    const bk_grow_range *of; // Inside of the room, from the inside out.
    uint32_t count;
} bk_grow_ranges;

/// `room` has `BK_GROW_ROOM` of them. There is always one, which is the whole text.
bk_grow_ranges bk_grow_ranges_find(const bk_grow_place *place, bk_grow_range *room);

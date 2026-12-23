// What a double click selects beside a bracket or a quote: all that is inside of them, as with
// `doubleClickSelectsBlock` of Monaco. Anywhere else, a double click selects a word.
#pragma once

#include "edit/cursor.h"
#include "edit/editor.h"
#include "language/bracket_pairs.h"

#include <stdbool.h>
#include <stdint.h>

/// Bytes of the text.
typedef struct bk_inside {
    uint32_t start;
    uint32_t end;
} bk_inside;

/// The text between two brackets, if the place is just inside of one of them, or of a string of
/// one line, if it is just inside of one of its quotes. It may be empty. Without `pairs`, or with
/// the line of the place not coloured, only the other one is looked for. A string with letters
/// that are written from right to left is not a block, as in Monaco.
bool bk_block_at(bk_editor *editor, bk_bracket_pairs *pairs, bk_spot spot, bk_inside *block);

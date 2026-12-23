// What the brackets of a document answer: the ones of a range with their level, the pairs around
// it, and the pair of a place. As `bracketPairsImpl.ts` and `bracketPairsTree.ts` of Monaco, but a
// question takes a time that grows as a logarithm (`docs/budgets/brackets.md`).
//
// While `bk_bracket_pairs_is_complete` is false, the lines after `lines_known` have no brackets
// for these. A bracket whose pair may be there is not said to be unexpected.
#pragma once

#include "language/bracket_pairs.h"

#include <stdbool.h>
#include <stdint.h>

/// A bracket of the text.
typedef struct bk_bracket_at {
    uint32_t start; // Bytes.
    uint32_t end;
    uint32_t kind; // As `rules/bracket_kinds.h` numbers them.
} bk_bracket_at;

typedef struct bk_bracket_pair {
    bk_bracket_at open;
    bk_bracket_at close; // If `is_closed`.
    // Of the pair: where its closing bracket ends. Without one, where the one around it closes, or
    // the end of the text.
    uint32_t end;
    bool is_closed;
    uint32_t level;      // How many pairs are around it.
    uint32_t level_same; // How many of those open with the same text.
} bk_bracket_pair;

/// A bracket with the level that says its colour: the remainder of dividing it by how many there
/// are.
typedef struct bk_bracket_mark {
    bk_bracket_at at;
    int32_t level;       // Only pairs with colours count. One that nothing opens has one less.
    uint32_t level_same; // With `independentColorPoolPerBracketType`.
    bool is_unexpected;  // It has no pair.
} bk_bracket_mark;

typedef struct bk_bracket_range {
    uint32_t start; // Bytes.
    uint32_t end;
} bk_bracket_range;

/// Where the answers go, and how many there were. With `has_more`, the ones after the last one did
/// not fit.
typedef struct bk_bracket_found_marks {
    bk_bracket_mark *marks;
    uint32_t max;
    uint32_t count;
    bool has_more;
} bk_bracket_found_marks;

typedef struct bk_bracket_found_pairs {
    bk_bracket_pair *pairs;
    uint32_t max;
    uint32_t count;
    bool has_more;
} bk_bracket_found_pairs;

/// `getBracketsInRange`: the brackets that touch a range, in order. `only_coloured`: without those
/// of the closed pairs that `colorizedBracketPairs` leaves out, which do not count as levels.
void bk_bracket_find_marks(bk_bracket_pairs *pairs, bk_bracket_range range, bool only_coloured,
    bk_bracket_found_marks *found);

/// `getBracketPairsInRange`: the pairs that touch a range, in the order of their start.
void bk_bracket_find_pairs(
    bk_bracket_pairs *pairs, bk_bracket_range range, bk_bracket_found_pairs *found);

/// `matchBracket`: the closed pair with a bracket at a place, or beside it. With two of them, the
/// one after the place.
bool bk_bracket_find_match(bk_bracket_pairs *pairs, uint32_t place, bk_bracket_pair *found);

/// `findEnclosingBrackets`: the closest closed pair with the place inside. At the start of its
/// first bracket, or at the end of its last one, a place is out.
bool bk_bracket_find_enclosing(bk_bracket_pairs *pairs, uint32_t place, bk_bracket_pair *found);

/// The closest pair with the place inside, as before, also if nothing closes it.
bool bk_bracket_find_around(bk_bracket_pairs *pairs, uint32_t place, bk_bracket_pair *found);

/// `findPrevBracket`: the last bracket that starts before a place and that opens or closes a pair.
bool bk_bracket_find_previous(bk_bracket_pairs *pairs, uint32_t place, bk_bracket_at *found);

/// `findNextBracket`: the first one that ends after it.
bool bk_bracket_find_next(bk_bracket_pairs *pairs, uint32_t place, bk_bracket_at *found);

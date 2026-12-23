// The guides of the pairs of brackets: the line down from an open bracket to the one that closes
// it, and the ones across that join both with it. `getLinesBracketGuides` of Monaco.
#pragma once

#include "language/bracket_find.h"
#include "language/bracket_pairs.h"

#include <stdbool.h>
#include <stdint.h>

/// `guides.bracketPairs` and `guides.bracketPairsHorizontal`, as `"active"`.
typedef enum bk_bracket_across {
    BK_BRACKET_ACROSS_NONE,
    BK_BRACKET_ACROSS_ACTIVE,
    BK_BRACKET_ACROSS_ALL,
} bk_bracket_across;

typedef struct bk_bracket_guides_options {
    uint32_t line_first;
    uint32_t line_last;
    uint32_t active; // A place: the pair closest around it is active. `BK_INDEX_NONE` for none.
    bool has_inactive;
    bool highlights_active;
    bk_bracket_across across;
    bool by_kind; // `independentColorPoolPerBracketType`.
} bk_bracket_guides_options;

/// A guide in a line. A place in the text is a byte of the text, or `BK_INDEX_NONE` for none.
typedef struct bk_bracket_guide {
    uint32_t line;
    uint32_t visible; // The visible column where it is, from 1, or 0 if `from` says where.
    uint32_t from;    // Where it starts, of a pair in one line.
    uint32_t to;      // Of one across: where it ends.
    uint32_t after;   // If the line is wrapped, it is only in the rows after the one with this.
    uint32_t before;  // And only in the rows up to the one with this.
    uint32_t level;   // Says its colour, as `bk_bracket_mark.level`.
    uint32_t order;   // Of its pair and its part. Two in the same column go by it.
    bool is_across;
    bool is_top; // Of one across: at the top of the line, and not at its bottom.
    bool is_active;
} bk_bracket_guide;

typedef struct bk_bracket_found_guides {
    bk_bracket_guide *guides;
    uint32_t max;
    uint32_t count;
    bool has_more; // Some did not fit, of here or of the pairs.
} bk_bracket_found_guides;

/// The guides of some lines, by line and then by column. `room` is for the pairs that touch them.
void bk_bracket_guides(bk_bracket_pairs *pairs, const bk_bracket_guides_options *options,
    bk_bracket_found_pairs *room, bk_bracket_found_guides *found);

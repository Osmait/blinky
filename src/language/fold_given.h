// The ranges that an app gives, from a server or from its own parser, as a list that can be folded:
// `sanitizeRanges` of Monaco.
#pragma once

#include "language/fold_ranges.h"

#include <stdint.h>

/// Monaco counts the ranges of each level up to this one, without it.
#define BK_FOLD_LEVELS_COUNTED 30U

typedef struct bk_fold_given {
    uint32_t start_line;
    uint32_t end_line; // The last one. Without more lines than the first one, it is left out.
    uint32_t room;     // Of the core, which writes in it.
    uint8_t kind;
} bk_fold_given;

/// Puts them in order, in their own place: of two that start in the same line, the first one of the
/// app stays. `lines` are the ones of the text, and `limit` how many can be. Answers how many there
/// would be without a limit.
uint32_t bk_fold_given_take(
    bk_fold_given *ranges, uint32_t count, uint32_t lines, uint32_t limit, bk_fold_list *list);

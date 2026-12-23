// The ranges that an app gives, from a server or from its own parser, as a list that can be folded:
// `sanitizeRanges` of Monaco.
#pragma once

#define BLK_UNSTABLE
#include "blinky.h"

#include "language/fold_ranges.h"

#include <stdint.h>

/// Monaco counts the ranges of each level up to this one, without it.
#define BK_FOLD_LEVELS_COUNTED 30U

/// `kind` is up to `UINT8_MAX`.
typedef blk_fold_given bk_fold_given;

/// Puts them in order, in their own place: of two that start in the same line, the first one of the
/// app stays. `lines` are the ones of the text, and `limit` how many can be. Answers how many there
/// would be without a limit.
uint32_t bk_fold_given_take(
    bk_fold_given *ranges, uint32_t count, uint32_t lines, uint32_t limit, bk_fold_list *list);

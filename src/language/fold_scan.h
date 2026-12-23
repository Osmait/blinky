// Finds what can be folded from how each line starts: `computeRanges` of Monaco. It goes from the
// last line to the first one, in as many steps as it needs, and does not read the text.
#pragma once

#include "base/arena.h"
#include "language/fold_ranges.h"
#include "language/indents.h"

#include <stdbool.h>
#include <stdint.h>

/// What a line is inside of, from one to the next. What is deeper has no folds.
#define BK_FOLD_DEPTH_MAX 1024U
#define BK_FOLD_SCAN_LINES 16384U
/// Monaco counts the ranges of each depth up to this one, without it.
#define BK_FOLD_DEPTHS_COUNTED 1000U

typedef struct bk_fold_open {
    int32_t depth;      // -1 around everything, and -2 for the mark where a region ends.
    uint32_t end_above; // Where the range above this one ends, and one more line.
    uint32_t line;
} bk_fold_open;

typedef struct bk_fold_find {
    uint32_t start_line;
    uint32_t end_line;
    uint32_t depth;
} bk_fold_find;

typedef struct bk_fold_scan {
    bk_fold_open *open;
    uint32_t open_count;
    uint32_t marks_lost; // The marks that had no room, and what is between them is not looked at.
    bk_fold_find *finds; // From the last line to the first one.
    uint32_t finds_count;
    uint32_t finds_max; // Twice the largest limit.
    uint32_t *counts;   // How many there are of each depth.
    uint32_t limit;
    uint32_t found;   // How many there would be without a limit.
    uint32_t line;    // The lines from this one on were seen.
    bool is_off_side; // Blank lines belong to what is above them, as in Python.
    bool is_whole;    // The last line that is known is the last one of the text.
    bool is_deep;     // Something was too deep.
    uint64_t version; // Of the lines, when it started.
} bk_fold_scan;

/// `limit_max` goes up to `BK_FOLDS_MAX`.
bk_fold_scan bk_fold_scan_create(bk_arena *arena, uint32_t limit_max);

/// Starts again with the lines that are known now.
void bk_fold_scan_start(bk_fold_scan *scan, const bk_indents *indents, uint32_t limit);

/// Goes over `BK_FOLD_SCAN_LINES` lines more. False if it was over. The lines have to be the same
/// ones as when it started, which their version says.
bool bk_fold_scan_step(bk_fold_scan *scan, const bk_indents *indents);

/// What it found, when it is over: up to the limit.
void bk_fold_scan_give(const bk_fold_scan *scan, bk_fold_list *list);

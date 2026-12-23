// The changes inside of some lines that changed, letter by letter.
#pragma once

#include "base/arena.h"
#include "features/diff_align.h"
#include "features/diff_lines.h"
#include "features/diff_side.h"
#include "features/diff_slice.h"
#include "text/reader.h"

#include <stdbool.h>
#include <stdint.h>

/// What changes, with the place in both texts, and the lines that it changes. A change that only
/// adds a line does not change the one before it, although it may start at its end.
typedef struct bk_diff_detail {
    bk_byte start[BK_DIFF_SIDES];
    bk_byte end[BK_DIFF_SIDES];
    bk_diff_pair lines;
} bk_diff_detail;

typedef struct bk_diff_refine_options {
    bool is_trimmed; // The blanks at the ends of the lines do not count.
    bool has_parts;  // Parts of words, as `foo` in `fooBar`, change whole.
    bool has_raw;    // Also the shortest changes, before anything is done to read them better.
} bk_diff_refine_options;

typedef enum bk_diff_refine_stage {
    BK_DIFF_REFINE_COARSE = 0, // The lines do not fit, so they are one change.
    BK_DIFF_REFINE_FIRST,
    BK_DIFF_REFINE_RAW, // The second time, for the shortest changes.
    BK_DIFF_REFINE_SHOW_RAW,
    BK_DIFF_REFINE_LAST,
    BK_DIFF_REFINE_SHOW,
} bk_diff_refine_stage;

typedef struct bk_diff_refine {
    const bk_diff_text *texts;
    bk_diff_slice slices[BK_DIFF_SIDES];
    bk_diff_list list;
    bk_diff_list extra;
    bk_diff_list made;
    bk_diff_pair lines;
    bk_diff_slice_kind kind;
    bk_diff_refine_options options;
    bk_diff_refine_stage stage;
    uint32_t shown;
    bool is_late;
    bool is_full; // It has fewer changes than it should, for want of memory.
} bk_diff_refine;

/// What a call of `bk_diff_refine_run` found.
typedef enum bk_diff_refine_answer {
    BK_DIFF_REFINE_MORE = 0,
    BK_DIFF_REFINE_FOUND,
    BK_DIFF_REFINE_FOUND_RAW,
    BK_DIFF_REFINE_END,
} bk_diff_refine_answer;

bk_diff_refine bk_diff_refine_create(
    bk_arena *arena, uint32_t units_max, uint32_t lines_max, uint32_t pairs_max);

/// Starts with the lines of a change of two texts, which have to stay.
void bk_diff_refine_open(bk_diff_refine *refine, bk_diff_align *align, const bk_diff_text *texts,
    const bk_diff_pair *lines, bk_diff_steps *steps);

/// The next change, or nothing yet.
bk_diff_refine_answer bk_diff_refine_run(bk_diff_refine *refine, bk_diff_align *align,
    bk_diff_steps *steps, uint32_t *work, bk_diff_detail *found);

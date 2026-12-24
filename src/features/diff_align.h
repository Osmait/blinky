// The changes between two sides, with the way that fits their size, and in memory that others use
// too when it is not running.
#pragma once

#include "features/diff_side.h"
#include "features/diff_table.h"
#include "features/diff_walk.h"

#include <stdbool.h>
#include <stdint.h>

/// Memory for one work after another. Nobody keeps anything there.
typedef struct bk_diff_desk {
    void *memory;
    uint64_t size_bytes;
} bk_diff_desk;

typedef struct bk_diff_align {
    bk_diff_desk desk;
    uint32_t snakes_max;
    bk_diff_side sides[BK_DIFF_SIDES];
    bk_diff_table table;
    bk_diff_walk walk;
    bk_diff_answer answer;
    bool has_table;
} bk_diff_align;

/// The memory of the desk for sides of so many items.
uint64_t bk_diff_align_bytes(uint32_t items_max, uint32_t snakes_max);

/// Starts. Without `may_use_table`, it is always the way of long texts.
void bk_diff_align_open(
    bk_diff_align *align, const bk_diff_side *sides, bool may_use_table, bk_diff_steps *steps);

/// Goes on until it does not say BK_DIFF_MORE. The changes are always true. If it had no memory,
/// some may be larger than they should. If it had no steps, the only change is everything that was
/// not written before the memory ended.
bk_diff_answer bk_diff_align_run(
    bk_diff_align *align, bk_diff_steps *steps, uint32_t *work, bk_diff_list *found);

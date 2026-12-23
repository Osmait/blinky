// The changes between two short sides, with a table of all against all: the alignment with the best
// score, where equal things in a row are worth more. It is what Monaco uses for files of less than
// 1,700 lines together, and for changes of less than 500 letters.
#pragma once

#include "base/arena.h"
#include "features/diff_side.h"

#include <stdbool.h>
#include <stdint.h>

/// Of both sides together, one less than these.
#define BK_DIFF_TABLE_LINES 1700U
#define BK_DIFF_TABLE_LETTERS 500U

typedef enum bk_diff_answer {
    BK_DIFF_MORE = 0, // It did its work, and there is more.
    BK_DIFF_FOUND,
    BK_DIFF_LATE, // The steps ended.
    BK_DIFF_FULL, // The memory ended.
} bk_diff_answer;

typedef struct bk_diff_table {
    double *scores; // Of the last row, for each item of the second side.
    double *bonus;  // What an item of the second side is worth when it is equal.
    uint32_t *runs; // How many things in a row are the same up to there.
    uint8_t *ways;  // Two bits for each cell.
    uint32_t row;
} bk_diff_table;

bk_diff_table bk_diff_table_create(bk_arena *arena);

/// Whether two sides are short enough for it.
bool bk_diff_table_fits(const bk_diff_side *sides);

/// Starts with two sides, which are not empty. BK_DIFF_LATE if there are no steps for all.
bk_diff_answer bk_diff_table_open(
    bk_diff_table *table, const bk_diff_side *sides, bk_diff_steps *steps);

/// Goes on with the same sides, some rows in each call, and at the end writes the changes.
bk_diff_answer bk_diff_table_run(
    bk_diff_table *table, const bk_diff_side *sides, uint32_t *work, bk_diff_list *found);

/// What a line of so many units is worth when it is equal, with its blanks too.
double bk_diff_table_worth(uint32_t units);

// Two changes with very little between them are easier to read as one.
#pragma once

#include "features/diff_side.h"
#include "features/diff_slice.h"

#include <stdbool.h>
#include <stdint.h>

/// Joins large changes of lines with almost nothing between them, such as a `}`.
void bk_diff_join_lines(const bk_diff_side *sides, bk_diff_list *list);

/// Joins changes of letters with one or two letters between them.
void bk_diff_join_near(bk_diff_list *list);

/// Joins long changes of letters with a short text between them, and takes in the few letters that
/// a long change leaves at the start or at the end of a line.
void bk_diff_join_long(const bk_diff_slice *slices, bk_diff_list *list);

/// Whether two changes are long enough for that, with the size of each side of both: its letters
/// and forty more for each line.
bool bk_diff_join_is_long(const uint64_t *before, const uint64_t *after);

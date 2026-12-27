// From one problem to the next one, as `MarkerList` of Monaco: the errors and warnings of one text
// or of several.
#pragma once

#define BLK_UNSTABLE
#include "blinky.h"

#include <stdbool.h>
#include <stdint.h>

/// By file, and then by place or from the worst one. Two that are the same go by their `id`.
void bk_problems_sort(blk_problem *problems, uint32_t count, bool is_by_severity);

/// The one after or before the current one, going around. Without a current one, the first of
/// the list that has the place or starts after it, as `_initIdx` of Monaco. `BK_INDEX_NONE` if
/// there are none.
uint32_t bk_problems_next(
    const blk_problem *problems, uint32_t count, const blk_problems_question *question);

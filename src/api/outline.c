// The part of `blinky.h` about symbols and problems, over `src/features/outline.h` and
// `src/features/problems.h`.
#define BLK_UNSTABLE
#include "blinky.h"

#include "base/assert.h"
#include "features/outline.h"
#include "features/problems.h"
#include "rules/grammar.h"

#include <stdbool.h>
#include <stddef.h>
#include <stdint.h>

_Static_assert(BK_INDEX_NONE == UINT32_MAX, "as blinky.h says");

blk_result blk_symbols_at(
    const blk_symbol *symbols, uint32_t count, uint64_t place, uint32_t *found) {
    BK_ASSERT(found != NULL);
    if ((symbols == NULL && count > 0) || count == BK_INDEX_NONE) return BLK_INVALID;
    if (!bk_outline_is_good(symbols, count)) return BLK_INVALID;
    *found = bk_outline_at(symbols, count, place);
    BK_ASSERT(*found == BK_INDEX_NONE || *found < count);
    return BLK_OK;
}

blk_result blk_symbols_mark(
    blk_symbol *symbols, uint32_t count, blk_outline_mark *marks, uint32_t marks_count) {
    if ((symbols == NULL && count > 0) || count == BK_INDEX_NONE) return BLK_INVALID;
    if ((marks == NULL && marks_count > 0) || marks_count == BK_INDEX_NONE) return BLK_INVALID;
    if (!bk_outline_is_good(symbols, count)) return BLK_INVALID;
    if (!bk_outline_marks_are_good(marks, marks_count)) return BLK_INVALID;
    BK_ASSERT(count < BK_INDEX_NONE);
    BK_ASSERT(marks_count < BK_INDEX_NONE);
    (void)bk_outline_mark(symbols, count, marks, marks_count);
    return BLK_OK;
}

static blk_result problems_check(const blk_problem *problems, uint32_t count) {
    if ((problems == NULL && count > 0) || count == BK_INDEX_NONE) return BLK_INVALID;
    BK_ASSERT(problems != NULL || count == 0);
    for (uint32_t index = 0; index < count; index += 1) {
        const blk_problem *problem = &problems[index];
        if (problem->start > problem->end) return BLK_INVALID;
        if (problem->reserved != 0) return BLK_UNSUPPORTED;
    }
    BK_ASSERT(count < BK_INDEX_NONE);
    return BLK_OK;
}

blk_result blk_problems_sort(blk_problem *problems, uint32_t count, uint32_t order) {
    if (order > BLK_PROBLEMS_BY_SEVERITY) return BLK_UNSUPPORTED;
    const blk_result known = problems_check(problems, count);
    if (known != BLK_OK) return known;
    BK_ASSERT(problems != NULL || count == 0);
    BK_ASSERT(order <= BLK_PROBLEMS_BY_SEVERITY);
    bk_problems_sort(problems, count, order == BLK_PROBLEMS_BY_SEVERITY);
    return BLK_OK;
}

blk_result blk_problems_next(const blk_problem *problems, uint32_t count,
    const blk_problems_question *question, uint32_t *next) {
    BK_ASSERT(question != NULL);
    BK_ASSERT(next != NULL);
    if (question->reserved != 0) return BLK_UNSUPPORTED;
    if ((problems == NULL && count > 0) || count == BK_INDEX_NONE) return BLK_INVALID;
    // From the one that is shown, only that one and the next: `blk_problems_sort` read all of them,
    // and going through a list takes a step for each. The nearest to the cursor may be any.
    const bool is_shown = question->current < count;
    blk_result known = is_shown ? problems_check(&problems[question->current], 1)
                                : problems_check(problems, count);
    if (known != BLK_OK) return known;
    const uint32_t found = bk_problems_next(problems, count, question);
    BK_ASSERT(found < count || found == BK_INDEX_NONE);
    if (is_shown) known = problems_check(&problems[found], 1);
    if (known != BLK_OK) return known;
    *next = found;
    return found == BK_INDEX_NONE ? BLK_NOTHING_TO_DO : BLK_OK;
}

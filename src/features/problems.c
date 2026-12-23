#include "features/problems.h"

#include "blinky.h"

#include "base/assert.h"
#include "base/sort.h"
#include "rules/grammar.h"

#include <stdbool.h>
#include <stddef.h>
#include <stdint.h>

typedef struct problems_sorted {
    blk_problem *problems;
    uint32_t count;
    bool is_by_severity;
} problems_sorted;

static bool problems_is_after(const void *context, uint32_t a, uint32_t b) {
    const problems_sorted *self = context;
    BK_ASSERT(a < self->count);
    BK_ASSERT(b < self->count);
    const blk_problem *one = &self->problems[a];
    const blk_problem *other = &self->problems[b];
    if (one->file != other->file) return one->file > other->file;
    const bool is_worse_first = one->severity != other->severity;
    if (self->is_by_severity && is_worse_first) return one->severity < other->severity;
    if (one->start != other->start) return one->start > other->start;
    if (one->end != other->end) return one->end > other->end;
    if (is_worse_first) return one->severity < other->severity;
    return one->id > other->id;
}

static void problems_swap(void *context, uint32_t a, uint32_t b) {
    const problems_sorted *self = context;
    BK_ASSERT(a < self->count);
    BK_ASSERT(b < self->count);
    const blk_problem kept = self->problems[a];
    self->problems[a] = self->problems[b];
    self->problems[b] = kept;
}

void bk_problems_sort(blk_problem *problems, uint32_t count, bool is_by_severity) {
    BK_ASSERT(problems != NULL || count == 0);
    BK_ASSERT(count < BK_INDEX_NONE);
    problems_sorted self = {.problems = problems, .count = count, .is_by_severity = is_by_severity};
    bk_sort(&(bk_sort_by){.is_after = problems_is_after, .swap = problems_swap, .context = &self},
        count);
}

// Monaco: `_initIdx`, for a file without problems: the ones of the files around it.
static uint32_t problems_outside(
    const blk_problem *problems, uint32_t count, const blk_problems_question *question) {
    BK_ASSERT(count > 0);
    uint32_t after = 0;
    while (after < count && problems[after].file < question->file) after += 1;
    BK_ASSERT(after == count || problems[after].file > question->file);
    if (question->is_next != 0) return after == count ? 0 : after;
    return after == 0 ? count - 1U : after - 1U;
}

uint32_t bk_problems_next(
    const blk_problem *problems, uint32_t count, const blk_problems_question *question) {
    BK_ASSERT(problems != NULL || count == 0);
    BK_ASSERT(count < BK_INDEX_NONE);
    const bool is_next = question->is_next != 0;
    if (count == 0) return BK_INDEX_NONE;
    if (question->current < count) {
        if (is_next) return question->current + 1U == count ? 0 : question->current + 1U;
        return question->current == 0 ? count - 1U : question->current - 1U;
    }
    uint32_t last = BK_INDEX_NONE; // Of the file.
    for (uint32_t index = 0; index < count; index += 1) {
        const blk_problem *problem = &problems[index];
        if (problem->file != question->file) continue;
        last = index;
        if (question->place > problem->end) continue;
        const bool is_inside = question->place >= problem->start;
        if (is_inside || is_next) return index;
        return index == 0 ? count - 1U : index - 1U;
    }
    if (last == BK_INDEX_NONE) return problems_outside(problems, count, question);
    // Monaco compares the place with the ones of the next file, or goes to an end of the list.
    // With one file it is the same.
    if (!is_next) return last;
    return last + 1U == count ? 0 : last + 1U;
}

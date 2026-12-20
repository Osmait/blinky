#include "base/fold.h"

#include "base/assert.h"
#include "base/unicode_folds.h"

#include <stdbool.h>
#include <stdint.h>

#define FOLDS_COUNT ((uint32_t)(sizeof(unicode_folds) / sizeof(unicode_folds[0])))
#define POINT_MAX 0x10FFFFU

// The columns of the table.
#define FOLD_FIRST 0U
#define FOLD_LAST 1U
#define FOLD_STEP 2U
#define FOLD_DISTANCE 3U

static bool fold_has(const uint32_t *run, uint32_t point) {
    BK_ASSERT(run[FOLD_FIRST] <= run[FOLD_LAST]);
    BK_ASSERT(run[FOLD_STEP] == 1 || run[FOLD_STEP] == 2);
    if (point < run[FOLD_FIRST] || point > run[FOLD_LAST]) return false;
    return (point - run[FOLD_FIRST]) % run[FOLD_STEP] == 0;
}

uint32_t bk_fold(uint32_t point) {
    BK_ASSERT(point <= POINT_MAX);
    if (point < 0x80) return point >= 'A' && point <= 'Z' ? point + ('a' - 'A') : point;
    // The last run that starts at the letter or before it.
    uint32_t low = 0;
    uint32_t high = FOLDS_COUNT;
    while (high - low > 1) {
        const uint32_t middle = low + ((high - low) / 2U);
        if (unicode_folds[middle][FOLD_FIRST] <= point) {
            low = middle;
        } else {
            high = middle;
        }
    }
    const uint32_t *run = unicode_folds[low];
    // The distance goes around zero when the fold is before the letter.
    const uint32_t fold = fold_has(run, point) ? point + run[FOLD_DISTANCE] : point;
    BK_ASSERT(fold <= POINT_MAX);
    return fold;
}

uint32_t bk_fold_letters(uint32_t point, uint32_t letters[BK_FOLD_LETTERS_MAX]) {
    const uint32_t fold = bk_fold(point);
    letters[0] = fold;
    uint32_t count = 1;
    for (uint32_t index = 0; index < FOLDS_COUNT; index += 1) {
        const uint32_t *run = unicode_folds[index];
        const uint32_t other = fold - run[FOLD_DISTANCE];
        if (!fold_has(run, other)) continue;
        BK_ASSERT(count < BK_FOLD_LETTERS_MAX);
        letters[count] = other;
        count += 1;
    }
    BK_ASSERT(count >= 1);
    return count;
}

// The first letter of a run from one on, or `BK_FOLD_NONE`. `shift` moves the run to its folds.
static uint32_t fold_run_next(const uint32_t *run, uint32_t shift, uint32_t point) {
    const uint32_t first = run[FOLD_FIRST] + shift;
    const uint32_t last = run[FOLD_LAST] + shift;
    BK_ASSERT(first <= last);
    BK_ASSERT(last <= POINT_MAX);
    if (point > last) return BK_FOLD_NONE;
    if (point <= first) return first;
    return point + ((point - first) % run[FOLD_STEP]);
}

uint32_t bk_fold_next(uint32_t point) {
    BK_ASSERT(point <= POINT_MAX);
    uint32_t next = BK_FOLD_NONE;
    for (uint32_t index = 0; index < FOLDS_COUNT; index += 1) {
        const uint32_t *run = unicode_folds[index];
        const uint32_t from = fold_run_next(run, 0, point);
        const uint32_t to = fold_run_next(run, run[FOLD_DISTANCE], point);
        if (from < next) next = from;
        if (to < next) next = to;
    }
    BK_ASSERT(next >= point);
    return next;
}

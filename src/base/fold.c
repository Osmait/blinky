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
    // Of the ones of ASCII, only two have a relative outside of it.
    if (fold < 0x80 && fold != 'k' && fold != 's') {
        const bool has_large = fold >= 'a' && fold <= 'z';
        if (has_large) letters[1] = fold - ('a' - 'A');
        return has_large ? 2U : 1U;
    }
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

uint32_t bk_fold_runs_count(void) {
    return FOLDS_COUNT;
}

bk_fold_run bk_fold_run_at(uint32_t index) {
    BK_ASSERT(index < FOLDS_COUNT);
    const uint32_t *run = unicode_folds[index];
    BK_ASSERT(run[FOLD_FIRST] <= run[FOLD_LAST]);
    BK_ASSERT(run[FOLD_DISTANCE] != 0);
    BK_ASSERT(run[FOLD_STEP] == 1 || run[FOLD_STEP] == 2);
    return (bk_fold_run){.first = run[FOLD_FIRST],
        .last = run[FOLD_LAST],
        .step = run[FOLD_STEP],
        .distance = run[FOLD_DISTANCE]};
}

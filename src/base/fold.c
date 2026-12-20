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
    BLK_ASSERT(run[FOLD_FIRST] <= run[FOLD_LAST]);
    BLK_ASSERT(run[FOLD_STEP] == 1 || run[FOLD_STEP] == 2);
    if (point < run[FOLD_FIRST] || point > run[FOLD_LAST]) return false;
    return (point - run[FOLD_FIRST]) % run[FOLD_STEP] == 0;
}

uint32_t blk_fold(uint32_t point) {
    BLK_ASSERT(point <= POINT_MAX);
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
    BLK_ASSERT(fold <= POINT_MAX);
    return fold;
}

uint32_t blk_fold_letters(uint32_t point, uint32_t letters[BLK_FOLD_LETTERS_MAX]) {
    const uint32_t fold = blk_fold(point);
    letters[0] = fold;
    uint32_t count = 1;
    for (uint32_t index = 0; index < FOLDS_COUNT; index += 1) {
        const uint32_t *run = unicode_folds[index];
        const uint32_t other = fold - run[FOLD_DISTANCE];
        if (!fold_has(run, other)) continue;
        BLK_ASSERT(count < BLK_FOLD_LETTERS_MAX);
        letters[count] = other;
        count += 1;
    }
    BLK_ASSERT(count >= 1);
    return count;
}

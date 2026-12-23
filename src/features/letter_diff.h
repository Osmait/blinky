// What changes from one short text to another, letter by letter: `stringDiff` of Monaco, with the
// same answers. A formatter and a suggestion in the line need it. The one of two whole files is
// `diff.h`, which is another one, and says it better for a person.
//
// It is made once, for texts of up to `letters_max` letters, and used as many times as wanted.
#pragma once

#include "base/arena.h"

#include <stdbool.h>
#include <stdint.h>

#define BK_LETTER_DIFF_SIDES 2U

typedef struct bk_letter_diff_limits {
    uint32_t letters_max; // Of each text. Up to 2^28.
    // How many rounds are remembered, up to 32,767. It takes `8 * n * n` bytes. Monaco has 1,447.
    // After them the answer is as short, but it may be another one.
    uint32_t rounds_max;
} bk_letter_diff_limits;

/// In letters of each text. What is between two of them is the same.
typedef struct bk_letter_change {
    uint32_t start[BK_LETTER_DIFF_SIDES];
    uint32_t count[BK_LETTER_DIFF_SIDES];
} bk_letter_change;

typedef struct bk_letter_diff {
    bk_letter_diff_limits limits;
    uint32_t *letters[BK_LETTER_DIFF_SIDES]; // Code points, that the caller writes: before, after.
    uint32_t counts[BK_LETTER_DIFF_SIDES];   // The same.
    // How far each diagonal goes, from the start and from the end, and how far they went before.
    int32_t *points[BK_LETTER_DIFF_SIDES];
    int32_t *rounds[BK_LETTER_DIFF_SIDES];
    bk_letter_change *changes; // The answer.
    uint32_t changes_count;
    uint32_t changes_max;
    uint64_t steps; // Left.
} bk_letter_diff;

bk_letter_diff bk_letter_diff_create(bk_arena *arena, const bk_letter_diff_limits *limits);

/// Finds the changes from the first text to the second one. With `is_pretty` each one goes where a
/// person would say, if there is a choice. False if it takes more than `steps_max` letters looked
/// at: then the answer is one change with everything.
bool bk_letter_diff_run(bk_letter_diff *self, bool is_pretty, uint64_t steps_max);

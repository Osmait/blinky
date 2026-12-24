// Letters that are the same in another case, with the simple rules of Unicode: one letter is always
// one letter. JavaScript does the same when a search ignores the case.
#pragma once

#include <stdint.h>

/// How many letters can be the same one, as `s`, `S` and the long `ſ`.
#define BK_FOLD_LETTERS_MAX 4U

/// The letter without its case. For most letters, itself.
uint32_t bk_fold(uint32_t point);

/// Letters at the same distance of their folds: all of them, or one yes and one no.
typedef struct bk_fold_run {
    uint32_t first;
    uint32_t last;
    uint32_t step;
    uint32_t distance; // Added to a letter it gives its fold, around zero if that is before.
} bk_fold_run;

/// Every letter that is not its own fold is in one of these, and there are `bk_fold_runs_count`.
/// They are in the order of their letters.
bk_fold_run bk_fold_run_at(uint32_t index);
uint32_t bk_fold_runs_count(void);

/// All the letters that are the same as one, with itself, and answers how many. It looks at the
/// whole table.
uint32_t bk_fold_letters(uint32_t point, uint32_t letters[BK_FOLD_LETTERS_MAX]);

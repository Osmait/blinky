// Letters that are the same in another case, with the simple rules of Unicode: one letter is always
// one letter. JavaScript does the same when a search ignores the case.
#pragma once

#include <stdint.h>

/// How many letters can be the same one, as `s`, `S` and the long `ſ`.
#define BLK_FOLD_LETTERS_MAX 4U

/// The letter without its case. For most letters, itself.
uint32_t blk_fold(uint32_t point);

/// All the letters that are the same as one, with itself, and answers how many. It looks at the
/// whole table.
uint32_t blk_fold_letters(uint32_t point, uint32_t letters[BLK_FOLD_LETTERS_MAX]);

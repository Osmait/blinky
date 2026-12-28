// What a letter is for the words of Vim, and its case.
#pragma once

#include "vim/scratch.h"
#include "vim/structs.h"

#include <stdbool.h>
#include <stdint.h>

/// 0 is blank, 1 punctuation, 2 a word, and the others are of a script: CJK, Hangul, emoji.
uint32_t bk_vim_letter_kind(const bk_vim_keywords *keywords, uint32_t letter, bool is_big);

bk_vim_keywords bk_vim_keywords_usual(void);

/// Reads a value of `'iskeyword'`. False if it makes no sense.
bool bk_vim_keywords_read(bk_vim_keywords *keywords, bk_vim_text value);
bool bk_vim_keywords_have(const bk_vim_keywords *keywords, uint32_t letter);

/// The next letters in a row that a word may have, from one on. False if there are no more.
bool bk_vim_keywords_run(
    const bk_vim_keywords *keywords, uint32_t from, uint32_t *first, uint32_t *last);

/// The kinds that are of a script, all of them together.
#define BK_VIM_KIND_SCRIPTS UINT32_MAX

/// The next letters in a row of a kind from 3 on, as `bk_vim_keywords_run`.
bool bk_vim_kind_run(uint32_t kind, uint32_t from, uint32_t *first, uint32_t *last);

/// The next kind of a script after one, from 2 on. BK_VIM_NOWHERE if there are no more.
uint32_t bk_vim_kind_after(uint32_t kind);

/// One letter in another case, as one letter: `ß` stays.
uint32_t bk_vim_upper(uint32_t letter);
uint32_t bk_vim_lower(uint32_t letter);
uint32_t bk_vim_other_case(uint32_t letter);

/// The iota under a letter of Greek, the only mark that has a case. An operator changes the letter
/// and not its marks, and `\U` of a `:s` changes both, as in Vim.
#define BK_VIM_MARK_IOTA 0x345U

bool bk_vim_is_digit(uint32_t letter);
bool bk_vim_is_hex(uint32_t letter);
bool bk_vim_is_alpha(uint32_t letter); // Of ASCII.

/// The number that a digit is, up to `f`.
uint32_t bk_vim_digit(uint32_t letter);

/// Reads a number and moves `at` after it. BK_VIM_NOWHERE if there is none. One that is too large
/// is half of what fits.
uint32_t bk_vim_number_read(bk_vim_text text, uint32_t *at);

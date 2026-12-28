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

/// The kind of a letter for `\<` and `\>`, or zero if it is of no word. The context is the
/// `bk_vim_keywords`.
uint32_t bk_vim_word_kind(void *context, uint32_t letter);

/// One letter in another case, as one letter: `ß` stays.
uint32_t bk_vim_upper(uint32_t letter);
uint32_t bk_vim_lower(uint32_t letter);
uint32_t bk_vim_other_case(uint32_t letter);

/// The iota under a letter of Greek, the only mark that has a case. An operator changes the letter
/// and not its marks, and `\U` of a `:s` changes both, as in Vim.
#define BK_VIM_MARK_IOTA 0x345U

/// Adds a code point to a letter, which may have none yet. False if it is of the next one, or does
/// not fit.
bool bk_vim_letter_add(bk_vim_letter *letter, uint32_t point);
/// A letter of one code point.
bk_vim_letter bk_vim_letter_of(uint32_t point);

bool bk_vim_is_digit(uint32_t letter);
bool bk_vim_is_hex(uint32_t letter);
bool bk_vim_is_alpha(uint32_t letter); // Of ASCII.

/// The number that a digit is, up to `f`.
uint32_t bk_vim_digit(uint32_t letter);

/// Reads a number and moves `at` after it. BK_VIM_NOWHERE if there is none. One that is too large
/// is half of what fits.
uint32_t bk_vim_number_read(bk_vim_text text, uint32_t *at);

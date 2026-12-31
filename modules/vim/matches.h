// Where a pattern is in the text of a window, and what `:s` puts in its place. One pattern is
// ready at a time: `bk_vim_match_set` is quick if it is the same as the last one.
#pragma once

#include "vim/scratch.h"
#include "vim/structs.h"

#include <stdbool.h>
#include <stdint.h>

/// What the options say about the case of the letters may be other for a command.
typedef enum bk_vim_case {
    BK_VIM_CASE_USUAL,
    BK_VIM_CASE_STAR, // `*`, which does not look at `'smartcase'`.
    BK_VIM_CASE_ANY,  // `:s///i`.
    BK_VIM_CASE_SAME, // `:s///I`.
} bk_vim_case;

/// Makes a pattern ready. False if it makes no sense, and the message says why.
bool bk_vim_match_set(bk_vim_window *window, bk_vim_text pattern, bk_vim_case letters);

/// The same for a range. With `keeps_end` the last line break of the text is the end of the last
/// line, and there is not one more after it.
bool bk_vim_match_set_range(
    bk_vim_window *window, bk_vim_text pattern, bk_vim_case letters, bool keeps_end);

/// The same, without a word if it makes no sense.
bool bk_vim_match_try(bk_vim_window *window, bk_vim_text pattern, bk_vim_case letters);

typedef enum bk_vim_found {
    BK_VIM_FOUND_NONE,
    BK_VIM_FOUND_ONE,
    BK_VIM_FOUND_SLOW, // The pattern takes too long, so nobody knows. It is not "none".
} bk_vim_found;

/// The first match that starts at a place or after it. It only looks: who asks says what is wrong.
bk_vim_found bk_vim_match_next(bk_vim_window *window, uint32_t from, bk_vim_match *match);

/// The same in a text that has something else before a place, which is not after `from`. NULL is
/// the document as it is.
bk_vim_found bk_vim_match_next_after(
    bk_vim_window *window, const bk_vim_before *before, uint32_t from, bk_vim_match *match);

/// The text of a group, from 0 to 9. It is empty if the group has nothing.
bk_vim_text bk_vim_match_group(
    const bk_vim_window *window, const bk_vim_match *match, uint32_t group);

/// Says that the pattern takes too long. Always false.
bool bk_vim_match_slow(bk_vim_window *window);

/// Where a look for all the matches of a row may start, if the ones that end up to a place of it do
/// not matter: the start of the row, or how far the last one came.
uint32_t bk_vim_looked_from(const bk_vim_window *window, uint32_t row, uint32_t place);

/// Keeps how far it came: a place where a match of the row ended, or its start.
void bk_vim_looked_keep(bk_vim_window *window, uint32_t row, uint32_t from);

/// `bk_vim_match_next` for who asks again and again: it does not try twice what takes too long.
bk_vim_found bk_vim_looked_next(bk_vim_window *window, uint32_t from, bk_vim_match *match);

/// Where to look for another match after one that took nothing.
uint32_t bk_vim_match_step(const bk_vim_window *window, uint32_t place);

/// The text of `:s` for a match, which may be the replacement itself. False if it is an expression
/// that makes no sense.
bool bk_vim_match_expand(bk_vim_window *window, const bk_vim_match *match, bk_vim_text replacement,
    bk_vim_text *expanded);

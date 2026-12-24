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

/// The first match that starts at a place or after it. False if there is none.
bool bk_vim_match_next(bk_vim_window *window, uint32_t from, bk_vim_match *match);

/// The same. `is_none` is that there is none for sure, and not a pattern that takes too long.
bool bk_vim_match_look(bk_vim_window *window, uint32_t from, bk_vim_match *match, bool *is_none);

/// Where to look for another match after one that took nothing.
uint32_t bk_vim_match_step(const bk_vim_window *window, uint32_t place);

/// The text of `:s` for a match, which may be the replacement itself. False if it is an expression
/// that makes no sense.
bool bk_vim_match_expand(bk_vim_window *window, const bk_vim_match *match, bk_vim_text replacement,
    bk_vim_text *expanded);

/// The value of a string or a number, as Vim writes them. False if it is something else.
bool bk_vim_literal_read(bk_vim_window *window, bk_vim_text written, bk_vim_text *value);

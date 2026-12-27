// Comments put and taken away line by line, as `gc` of Neovim, with `'commentstring'`.
#pragma once

#include "vim/structs.h"

#include <stdbool.h>
#include <stdint.h>

bool bk_vim_comment_region(bk_vim_window *window, const bk_vim_region *region);

/// `gcc`.
bool bk_vim_comment_lines(bk_vim_window *window, uint32_t count);

/// Where a row goes on after its `//`, or after the `/*` or `*` of the other ones, if the row
/// before ends in a comment too. Zero if not. `J` leaves the sign out, as with `j` in
/// `'formatoptions'`.
uint32_t bk_vim_comment_joined(const bk_vim_window *window, uint32_t row);

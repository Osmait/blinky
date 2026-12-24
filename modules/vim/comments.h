// Comments put and taken away line by line, as `gc` of Neovim, with `'commentstring'`.
#pragma once

#include "vim/structs.h"

#include <stdbool.h>
#include <stdint.h>

bool bk_vim_comment_region(bk_vim_window *window, const bk_vim_region *region);

/// `gcc`.
bool bk_vim_comment_lines(bk_vim_window *window, uint32_t count);

// The command line: `:`, `/` and `?`, and the question of `:s///c`.
#pragma once

#include "vim/structs.h"

#include <stdbool.h>
#include <stdint.h>

/// Opens it with a text that is already there. `count` is of the search.
void bk_vim_line_open(bk_vim_window *window, uint32_t kind, bk_vim_text text, uint32_t count);

bool bk_vim_line_key(bk_vim_window *window, uint32_t key, bool is_typed);
bool bk_vim_line_text(bk_vim_window *window, bk_vim_text text);

/// Goes back to the mode that was there, and does nothing.
void bk_vim_line_cancel(bk_vim_window *window);

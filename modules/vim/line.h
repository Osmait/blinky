// The command line: `:`, `/` and `?`, and the question of `:s///c`.
#pragma once

#include "vim/structs.h"

#include <stdbool.h>
#include <stdint.h>

/// Opens it with a text that is already there. `count` is of the search.
void bk_vim_line_open(bk_vim_window *window, uint32_t kind, bk_vim_text text, uint32_t count);

bool bk_vim_line_key(bk_vim_window *window, uint32_t key, bool is_typed);
bool bk_vim_line_text(bk_vim_window *window, bk_vim_text text);

/// The command of `d:` is done: the operator takes what is from the old cursor to the new one.
bool bk_vim_line_held(bk_vim_window *window);

/// A call ends and it still waits: where it starts, in the text that the app may change now.
void bk_vim_line_held_waits(bk_vim_window *window);

/// Goes back to the mode that was there, and does nothing.
void bk_vim_line_cancel(bk_vim_window *window);

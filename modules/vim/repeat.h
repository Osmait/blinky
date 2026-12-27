// `.` and the macros.
#pragma once

#include "vim/structs.h"

#include <stdbool.h>
#include <stdint.h>

/// `.`: types the last change again. `count` and `reg` are the ones typed before it, or zero. A
/// change that has a register keeps its own.
bool bk_vim_repeat_again(bk_vim_window *window, uint32_t count, uint32_t reg);

/// `q` and a register, and the `q` that ends it.
bool bk_vim_macro_start(bk_vim_window *window, uint32_t reg);
bool bk_vim_macro_end(bk_vim_window *window);

/// `@` and a register.
bool bk_vim_macro_type(bk_vim_window *window, uint32_t reg, uint32_t count);

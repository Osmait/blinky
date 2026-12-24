// `.` and the macros.
#pragma once

#include "vim/structs.h"

#include <stdbool.h>
#include <stdint.h>

/// `.`: types the last change again. `count` is zero if nobody typed one.
bool bk_vim_repeat_again(bk_vim_window *window, uint32_t count);

/// `q` and a register, and the `q` that ends it.
bool bk_vim_macro_start(bk_vim_window *window, uint32_t reg);
bool bk_vim_macro_end(bk_vim_window *window);

/// `@` and a register.
bool bk_vim_macro_type(bk_vim_window *window, uint32_t reg, uint32_t count);

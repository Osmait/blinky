// Which line goes first in the window, so that the cursor is seen with `'scrolloff'` around it:
// `move.c` of Vim. They only change `top`: `bk_vim_screen_set` moves the view.
#pragma once

#include "vim/screen_rows.h"

#include <stdbool.h>
#include <stdint.h>

/// A line at the top. With `is_put`, also when it is already seen.
void bk_vim_screen_top_at(bk_vim_screen *screen, uint32_t line, bool is_put);
void bk_vim_screen_bottom_at(bk_vim_screen *screen, uint32_t line, bool is_put);

/// In the middle. The rows after the text count if it `is_put`.
void bk_vim_screen_middle_at(
    bk_vim_screen *screen, uint32_t line, bool is_put, bool is_above_first);

/// What `'scrolloff'` needs to see a line. False if it is already so.
bool bk_vim_screen_fit(bk_vim_screen *screen, uint32_t line);

/// The line closest to another one where `'scrolloff'` lets the cursor be.
uint32_t bk_vim_screen_correct(const bk_vim_screen *screen, uint32_t line);

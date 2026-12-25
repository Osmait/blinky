// The rows that the window shows: the motions by them, and the commands that scroll. Without a
// view, or with one that has no size yet, they go by the lines of the text.
#pragma once

#include "vim/structs.h"
#include "vim/targets.h"

#include <stdbool.h>
#include <stdint.h>

/// False without a view, or before it has a size.
bool bk_vim_screen_is_known(const bk_vim_window *window);

/// `gj`, `g0`, `H` and the others.
bool bk_vim_screen_find(bk_vim_window *window, const bk_vim_move *move, bk_vim_target *target);

/// CTRL-E and CTRL-Y.
bool bk_vim_screen_lines(bk_vim_window *window, uint32_t count, bool is_down);

/// CTRL-F and CTRL-B, and with `is_half` CTRL-D and CTRL-U. `count` is zero if nobody typed it.
bool bk_vim_screen_page(bk_vim_window *window, uint32_t count, bool is_down, bool is_half);

typedef enum bk_vim_screen_place {
    BK_VIM_SCREEN_TOP,
    BK_VIM_SCREEN_MIDDLE,
    BK_VIM_SCREEN_BOTTOM,
} bk_vim_screen_place;

/// `zt`, `zz` and `zb`.
void bk_vim_screen_put(bk_vim_window *window, bk_vim_screen_place place);

/// After a command, the row of the cursor is one that the window shows, with `'scrolloff'` around.
/// One that is far goes to the middle.
void bk_vim_screen_follow(bk_vim_window *window);

/// The same after a command that a person typed, or the last one of the others. Between two of a
/// macro, a mapping or a `:g` nobody looks at the screen, so the next command that reads it, or the
/// end of the call, does it. `is_typed` is false for the end of a repetition.
void bk_vim_screen_follow_key(bk_vim_window *window, bool is_typed);

/// At the end of a call, the column of the cursor is seen too, if the lines do not wrap.
void bk_vim_screen_reveal(const bk_vim_window *window);

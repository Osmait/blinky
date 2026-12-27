// `f`, `t`, `F` and `T` that go on in the other lines of the window, with BLK_VIM_FINDS_LINES.
#pragma once

#include "vim/motions.h"
#include "vim/structs.h"

#include <stdbool.h>

/// As `bk_vim_find_letter`, over the lines that the window shows and the one of the place. Without
/// a view it has only that one. What is till a letter never goes over a line break: before the
/// first letter of a line it is the last one of the line above, and after the last one it is the
/// first one of the line below.
bool bk_vim_find_letter_lines(bk_vim_window *window, bk_vim_place *place, const bk_vim_find *find);

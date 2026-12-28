/// To which side the arrows go, and `h` and `l`, in a line from right to left.
#pragma once

#include "vim/structs.h"

#include <stdint.h>

/// The key that does what a person who typed this one wants: in a line from right to left,
/// `<Left>` and `h` go to the next letter, as in Neovim with `'rightleft'`. The others stay.
uint32_t bk_vim_side_key(bk_vim_window *window, uint32_t key);

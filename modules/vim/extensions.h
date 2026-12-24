// What Vim does not have by itself: the actions of the app, what surrounds a text, and comments.
#pragma once

#include "vim/structs.h"

#include <stdbool.h>
#include <stdint.h>

/// The key of a `<Plug>(name)`.
bool bk_vim_plug_key(bk_vim_window *window, uint32_t key);

/// An operator of these over a region, and its doubled form over some lines.
bool bk_vim_extend_region(bk_vim_window *window, bk_vim_operator op, const bk_vim_region *region);
bool bk_vim_extend_lines(bk_vim_window *window, bk_vim_operator op, uint32_t count);

/// The letter that an action or a pair waited for.
bool bk_vim_extend_letter(bk_vim_window *window, uint32_t key);

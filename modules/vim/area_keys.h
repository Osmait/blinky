// The keys that made the area of Visual mode, so that `.` types them again as Neovim 0.13: after
// `viwd` it takes the word that is there, whatever its size.
//
// An area that a line left, as `:normal! wv`, is of that line, whatever its keys did. A command
// that failed is not one of them. An area that no key makes again, as one of the mouse, of `gv` or
// of a page, is lost here, and `.` takes one as large.
#pragma once

#include "vim/structs.h"

#include <stdbool.h>
#include <stdint.h>

/// Before a key is done.
void bk_vim_area_key(bk_vim_window *window, uint32_t key);

/// After it: its command stays if it is whole and was done.
void bk_vim_area_done(bk_vim_window *window, bool is_done);

/// The area is of no key.
void bk_vim_area_lose(bk_vim_window *window);
/// The same, but if the key is of a line, as one of a `:normal`, that line may still make the area.
void bk_vim_area_lose_keys(bk_vim_window *window);

/// Writes the keys of the area for `.`, without the ones of the command over it that goes on now.
/// False if they are lost, and then nothing is written.
bool bk_vim_area_write(const bk_vim_window *window, bk_vim_repeat *record);

/// `.` over an area: types it again. With a count it is the one of the first command.
bool bk_vim_area_again(bk_vim_window *window, const bk_vim_repeat *repeat, uint32_t count);

/// A command failed. An area of `.` ends there, as in Vim.
void bk_vim_area_fails(bk_vim_window *window);

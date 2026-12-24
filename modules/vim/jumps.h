// The marks that a person sets, and the places where the cursor came from.
#pragma once

#include "vim/structs.h"

#include <stdbool.h>
#include <stdint.h>

/// CTRL-O and `''` come back to this place.
void bk_vim_jump_add(bk_vim_window *window, uint32_t place);

/// CTRL-O and CTRL-I. False if there are not so many.
bool bk_vim_jump_go(bk_vim_window *window, uint32_t count, bool is_back);

/// What a unit that starts again did to them goes away.
void bk_vim_jumps_restore(bk_vim_window *window);

/// Forgets them all, before the window closes.
void bk_vim_jumps_clear(bk_vim_window *window);

/// Where a mark is, by its letter. BK_VIM_NOWHERE if it is not set.
uint32_t bk_vim_letter_mark(const bk_vim_window *window, uint32_t letter);

/// `m`. False if there is no such mark.
bool bk_vim_letter_mark_set(bk_vim_window *window, uint32_t letter, uint32_t place);

/// The marks of a buffer go, before its document does.
void bk_vim_marks_clear(bk_vim_window *window);

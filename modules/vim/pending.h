// What was typed of a command that is not complete.
#pragma once

#include "vim/structs.h"

#include <stdbool.h>
#include <stdint.h>

/// One key more. `repeats` is for the ones that `.` does again. False if there are too many.
bool bk_vim_pending_add(bk_vim_window *window, uint32_t key, bool repeats);
void bk_vim_pending_clear(bk_vim_window *window);

/// How many times, of the operator and of the motion together. The first one is zero if nobody
/// typed it, and the other one is 1.
uint32_t bk_vim_count_typed(const bk_vim_window *window);

/// What was typed is the count of before, as the 2 of `2"a3x` and of `2d3w`. The next one
/// multiplies it.
void bk_vim_count_keep(bk_vim_window *window);
uint32_t bk_vim_count(const bk_vim_window *window);

/// An operator waits for its motion. The count until now is its own.
void bk_vim_pending_operator(bk_vim_window *window, bk_vim_operator op, uint32_t key);

/// The next key is the letter of a command.
bool bk_vim_await_letter(bk_vim_window *window, uint32_t key);

/// The command is complete and changed something: `.` does it again. If it started an insert, what
/// is typed goes with it. `area` is what it was over, or NULL.
void bk_vim_command_changed(bk_vim_window *window, const bk_vim_repeat *area);

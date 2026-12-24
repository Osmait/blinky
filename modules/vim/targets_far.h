// The motions that go to something that is looked for: a paragraph, a bracket, a mark, a letter.
#pragma once

#include "vim/structs.h"
#include "vim/targets.h"

#include <stdbool.h>

bool bk_vim_target_letter(bk_vim_window *window, const bk_vim_move *move, bk_vim_target *target);
bool bk_vim_target_text(
    const bk_vim_window *window, const bk_vim_move *move, bk_vim_target *target);
bool bk_vim_target_mark(bk_vim_window *window, const bk_vim_move *move, bk_vim_target *target);

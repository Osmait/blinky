// From where an operator starts and where its motion goes, to what it works on.
#pragma once

#include "vim/structs.h"
#include "vim/targets.h"

#include <stdbool.h>
#include <stdint.h>

/// `do_pending_operator` of Vim: the order of both ends, `v` and `V` after the operator, and what
/// an exclusive motion that ends in the first column takes.
bk_vim_region bk_vim_region_to(const bk_vim_window *window, bk_vim_operator op, bk_vim_place from,
    const bk_vim_target *target);

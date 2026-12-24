// The lines of `:` and of `/` that were typed, from the oldest to the last one. When there is no
// room, or there are more than `'history'`, the oldest ones go.
#pragma once

#include "vim/scratch.h"
#include "vim/structs.h"

#include <stdint.h>

/// Puts a line at the end, and takes out the one that was the same.
void bk_vim_history_add(bk_vim_history *history, bk_vim_text line, uint32_t lines_max);

/// The line number `index`. It is good until the next change.
bk_vim_text bk_vim_history_line(const bk_vim_history *history, uint32_t index);

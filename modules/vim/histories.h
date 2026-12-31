// The lines of `:` and of `/` that were typed, from the oldest to the last one. When there is no
// room, or there are more than `'history'`, the oldest ones go.
#pragma once

#include "vim/scratch.h"
#include "vim/structs.h"

#include <stdint.h>

/// Puts a line at the end, and takes out the one that was the same. `sign` is what it was typed
/// after, as `/` or `?`, or zero for a pattern that was typed after none of them.
void bk_vim_history_add(
    bk_vim_history *history, bk_vim_text line, uint8_t sign, uint32_t lines_max);

/// The line number `index`. It is good until the next change.
bk_vim_text bk_vim_history_line(const bk_vim_history *history, uint32_t index);

/// The same line, to be after another sign: the one that ends its pattern changes, and one that is
/// a letter of the pattern has a backslash.
bk_vim_text bk_vim_history_line_after(
    const bk_vim_history *history, uint32_t index, uint8_t sign, bk_vim_scratch *scratch);

// The values of `:let` and of `\=` in `:s`: strings, numbers, registers and `submatch()`, joined
// with dots. There are no other expressions.
#pragma once

#include "vim/registers.h"
#include "vim/scratch.h"
#include "vim/structs.h"

#include <stdbool.h>
#include <stdint.h>

/// The text of a register as it is now, without asking for the clipboard.
bk_vim_register_text bk_vim_value_register(const struct blk_vim *vim, uint32_t name);

/// Reads a value, up to its end, a `|` or a comment. `match` is the one of `submatch()`, or NULL.
/// If it is something else it says so and answers false: nobody writes a part of an expression.
bool bk_vim_value_read(
    bk_vim_window *window, bk_vim_text written, const bk_vim_match *match, bk_vim_text *value);

/// Where the argument of a `:let` ends: at a `|` or a comment that is not inside of a string.
uint32_t bk_vim_value_end(bk_vim_text text, uint32_t at);

// The indentation that the rules of the language give, as `'indentexpr'` does in Vim: the editor
// knows them. Where they say nothing it is the one of `'autoindent'`. `'smartindent'` turns them
// off.
#pragma once

#include "vim/scratch.h"
#include "vim/structs.h"

#include <stdbool.h>
#include <stdint.h>

/// What a line starts with, if a line break goes in at a place. For who has `'autoindent'`.
bk_vim_text bk_vim_indent_break(const bk_vim_window *window, bk_vim_place place);

/// What a line starts with that goes in over another one.
bk_vim_text bk_vim_indent_above(const bk_vim_window *window, uint32_t row);

/// Whether a letter that is typed at the cursor closes a bracket, with only blanks before it in its
/// line: then the line has as many columns of indentation as the one that opened it.
bool bk_vim_indent_closes(const bk_vim_window *window, uint32_t letter, uint32_t *columns);

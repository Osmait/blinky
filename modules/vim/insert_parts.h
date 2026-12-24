// The pieces of Insert mode that its files share.
#pragma once

#include "vim/scratch.h"
#include "vim/structs.h"

#include <stdbool.h>
#include <stdint.h>

/// A key that did something: `.` does it again, and the register `".` has it.
void bk_vim_insert_record(bk_vim_window *window, uint32_t key);

/// A letter as it is, after the CTRL-V that was recorded.
void bk_vim_insert_record_letter(bk_vim_window *window, uint32_t letter);

/// Writes a text where the cursor is, or over what is there in Replace mode.
bool bk_vim_insert_put(bk_vim_window *window, bk_vim_text text);

/// The key after CTRL-V, and the name of the register after CTRL-R.
bool bk_vim_insert_literal(bk_vim_window *window, uint32_t key);
bool bk_vim_insert_register(bk_vim_window *window, uint32_t key);

/// A key that writes or deletes: any one but the ones that end the insert or move the cursor. With
/// `is_known` false, it is of no use here.
bool bk_vim_insert_act(bk_vim_window *window, uint32_t key, bool *is_known);

/// The text of a block goes on only where the cursor is.
void bk_vim_insert_alone(bk_vim_window *window);

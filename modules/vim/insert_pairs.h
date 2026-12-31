// The pairs that Insert mode closes by itself, with BLK_VIM_CLOSES_PAIRS. The editor says which
// ones: by its language and its settings, and it remembers what was closed.
#pragma once

#include "vim/scratch.h"
#include "vim/structs.h"

#include <stdbool.h>
#include <stdint.h>

/// Before each key, also of a count or of a macro. The editor goes over what closed a pair until
/// its cursor leaves it, and it hears where the cursor is at the end of a call, or when a command
/// waits for room. It hears it here too, so that what comes is the same with any room, and as when
/// a person types one key after another (#807).
void bk_vim_pairs_hear(bk_vim_window *window);

/// A letter that closes a pair, or that goes over what closed it. With `*is_done` false it is a
/// letter as any other, and nothing changed. False if there is no room.
bool bk_vim_pair_type(bk_vim_window *window, bk_vim_text letter, bool *is_done);

/// Backspace between the two letters of a pair that was closed.
bool bk_vim_pair_delete(bk_vim_window *window, bool *is_done);

/// Enter between two brackets, after its line break: the indentation of the line of the cursor, and
/// the line of the bracket that closes. It gives how many bytes go after the cursor, or zero if it
/// wrote nothing.
uint32_t bk_vim_pair_break(const bk_vim_window *window, bk_vim_place at, bk_vim_build *build);

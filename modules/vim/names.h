// The name of a file or an address in the text: `gf` and the others, `gx`, and CTRL-R CTRL-F in a
// line of `:`. The app knows what there is with that name.
#pragma once

#include "vim/scratch.h"
#include "vim/structs.h"

#include <stdbool.h>
#include <stdint.h>

/// The name at a place or after it, as it is in the text and with the `'isfname'` of Neovim. With
/// `is_address`, `@` is of it too. `after` gets the column where it ends. False if there is none,
/// and it is said.
bool bk_vim_name_under(
    bk_vim_window *window, bk_vim_place at, bool is_address, bk_vim_text *name, uint32_t *after);

/// Asks the app for `command`, as `edit` or `split`, with the name under the cursor or the one of
/// the area. With `has_line`, the number after the name goes with it.
bool bk_vim_name_open(bk_vim_window *window, bk_vim_text command, bool has_line);

/// `gx`: the app opens it with another program.
bool bk_vim_name_open_outside(bk_vim_window *window);

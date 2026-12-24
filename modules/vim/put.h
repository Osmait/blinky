// `p` and the others, and what a register has when a command needs its text.
#pragma once

#include "vim/registers.h"
#include "vim/scratch.h"
#include "vim/structs.h"

#include <stdbool.h>
#include <stdint.h>

/// What a command that puts gets from a register.
typedef enum bk_vim_source {
    BK_VIM_SOURCE_TEXT,
    BK_VIM_SOURCE_NONE,  // Nobody wrote it.
    BK_VIM_SOURCE_WAITS, // The app was asked for the clipboard. The command is done again then.
} bk_vim_source;

/// The text is a copy, good until the end of the key. A name of zero is none.
bk_vim_source bk_vim_register_source(
    bk_vim_window *window, uint32_t name, bk_vim_register_text *text);

typedef struct bk_vim_put_how {
    uint32_t reg;
    uint32_t count;
    bool is_before;
    bool goes_after; // The cursor, as with `gp`.
    bool indents;    // `]p`.
    bool as_lines;   // `:put`.
} bk_vim_put_how;

bool bk_vim_put(bk_vim_window *window, const bk_vim_put_how *how);

/// `p` in Visual mode, in the place of the area. `keeps` is for `P`, which does not write the
/// registers.
bool bk_vim_put_region(bk_vim_window *window, const bk_vim_region *region, bk_vim_mode mode,
    const bk_vim_put_how *how, bool keeps);

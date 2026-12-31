// `p` and the others, what a register has when a command needs its text, and the keys of CTRL-R.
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

/// `+` or `*` if that is what a name asks for, and zero if not. No name is the one of the option.
uint32_t bk_vim_register_clipboard(const struct blk_vim *vim, uint32_t name);

/// Takes a key after CTRL-R, where no register was named yet. False if it is the name, or whatever
/// is in its place. With `is_good` false, the command has to fail, and the message says why.
bool bk_vim_paste_takes(bk_vim_window *window, bk_vim_paste *paste, uint32_t key, bool *is_good);

typedef struct bk_vim_put_how {
    uint32_t reg;
    uint32_t count;
    bool is_before;
    bool goes_after; // The cursor, as with `gp`.
    bool indents;    // `]p`.
    bool as_lines;   // `:put`.
} bk_vim_put_how;

bool bk_vim_put(bk_vim_window *window, const bk_vim_put_how *how);

/// The same with a text that is already here.
bool bk_vim_put_text(
    bk_vim_window *window, const bk_vim_register_text *text, const bk_vim_put_how *how);

/// Says that nobody wrote a register. Always false.
bool bk_vim_put_nothing(bk_vim_window *window, uint32_t name);

/// Says that there was no insert yet, or that it was too long, so `".` is not there. Always false.
bool bk_vim_put_untyped(bk_vim_window *window);

/// `p` in Visual mode, in the place of the area. With `is_before`, lines go over a block and not
/// under it. `keeps` is for `P`, which does not write the registers.
bool bk_vim_put_region(bk_vim_window *window, const bk_vim_region *region, bk_vim_mode mode,
    const bk_vim_put_how *how, bool keeps);

/// The same with `".`, whose keys are typed after this one. Letters and blocks are still selected,
/// for the first of those keys to change them.
bool bk_vim_put_typed(bk_vim_window *window, const bk_vim_region *region, bk_vim_mode mode,
    const bk_vim_put_how *how, bool keeps);

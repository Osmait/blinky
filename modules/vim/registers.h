// The registers of Vim. The text of all of them is in one room, which is kept without holes.
//
// The text of lines ends with a line break, as `getreg` gives it.
#pragma once

#include "vim/scratch.h"
#include "vim/structs.h"

#include <stdbool.h>
#include <stdint.h>

/// What a register has. The text is valid until the next change of any register.
typedef struct bk_vim_register_text {
    bk_vim_text text;
    bk_vim_kind kind;
    uint32_t width;
} bk_vim_register_text;

bool bk_vim_register_is_name(uint32_t name);
bool bk_vim_register_is_writable(uint32_t name);

/// False if nobody wrote it.
bool bk_vim_register_read(
    const bk_vim_registers *registers, uint32_t name, bk_vim_register_text *read);

/// Whether somebody wrote it, also with nothing. It is not for the ones that can only be read.
bool bk_vim_register_is_written(const bk_vim_registers *registers, uint32_t name);

/// Writes a register, or adds to it with a capital letter. `""` is `"0`, as `setreg` does it. False
/// if there is no room, and then all of them are as they were. The text is not of a register.
bool bk_vim_register_write(
    bk_vim_registers *registers, uint32_t name, const bk_vim_register_text *text);

/// Writes the keys of a macro, in the same way. A capital letter adds them to the last line that
/// the register has, and not in one more.
bool bk_vim_register_write_keys(bk_vim_registers *registers, uint32_t name, bk_vim_text keys);

/// What a yank and a delete do with a text. A name of zero is none. A delete with more than one
/// line, or `is_big`, goes to `"1`, and a small one to `"-`. Without a name the text also goes to
/// the ones of `clipboards`, which are BK_VIM_CLIPBOARD_...
bool bk_vim_register_yank(bk_vim_registers *registers, uint32_t name, uint32_t clipboards,
    const bk_vim_register_text *text);
bool bk_vim_register_delete(bk_vim_registers *registers, uint32_t name, uint32_t clipboards,
    const bk_vim_register_text *text, bool has_lines, bool is_big);

// Visual mode: the area, and its commands.
#pragma once

#include "vim/put.h"
#include "vim/structs.h"

#include <stdbool.h>
#include <stdint.h>

void bk_vim_visual_open(bk_vim_window *window, bk_vim_mode mode);

/// `v`, `V` and CTRL-V with their count, or zero: so many letters or lines, or so many times the
/// size of the last area that an operator had.
void bk_vim_visual_start(bk_vim_window *window, bk_vim_mode mode, uint32_t count);

/// An area of a size from the cursor on.
void bk_vim_visual_select(bk_vim_window *window, const bk_vim_repeat *size, uint32_t times);

/// The same for `.`: a block has the columns that the last one had, also inside of a tab.
void bk_vim_visual_repeat(bk_vim_window *window, const bk_vim_repeat *size, uint32_t times);

/// Goes back to Normal mode, and remembers the area for `gv`.
void bk_vim_visual_close(bk_vim_window *window);

/// The area as an operator has it.
bk_vim_region bk_vim_visual_region(const bk_vim_window *window);

/// The area for an operator, and leaves Visual mode with the cursor where it starts.
bk_vim_region bk_vim_visual_take(bk_vim_window *window, bk_vim_operator op);

/// Whether the cursor is at the left of a block.
bool bk_vim_visual_is_left(const bk_vim_window *window);

/// The bytes of a line that a block has. Both are its end if the line is too short.
typedef struct bk_vim_letters {
    uint32_t start;
    uint32_t end;
    bool is_short;
} bk_vim_letters;

bk_vim_letters bk_vim_block_letters(
    const bk_vim_window *window, uint32_t row, uint32_t left, uint32_t right);

/// `gv`.
bool bk_vim_visual_again(bk_vim_window *window);

/// Where the last area is, with its ends where the text moved them. False if there was none.
bool bk_vim_visual_last(const bk_vim_window *window, bk_vim_visual *visual);
void bk_vim_visual_keep(bk_vim_window *window, const bk_vim_visual *visual);

/// The same, for a command that ends with `bk_vim_changed`: `.` does it over an area again.
void bk_vim_visual_leave(bk_vim_window *window);

/// Keeps the area that is there now.
void bk_vim_visual_save(bk_vim_window *window);

/// A key of Visual mode that is not a motion. False if the command failed.
bool bk_vim_visual_key(bk_vim_window *window, uint32_t key, bool is_typed);

// What other commands do in Visual mode.

bool bk_vim_visual_operate(bk_vim_window *window, bk_vim_operator op);
bool bk_vim_visual_join(bk_vim_window *window, bool adds_spaces);
/// `p` and the others. The register and the count are the ones that were typed. `keeps` is for `P`,
/// which does not write the registers.
bool bk_vim_visual_put(bk_vim_window *window, const bk_vim_put_how *put, bool keeps);
bool bk_vim_visual_add(bk_vim_window *window, int64_t amount, bool grows);
bool bk_vim_visual_replace(bk_vim_window *window, const bk_vim_letter *letter);

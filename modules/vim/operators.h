// What the operators do with a region, and the commands that edit without one. Each one leaves the
// cursor of the window where Vim does. False if the command could not be done: it rings, and what
// waits of a mapping goes away.
#pragma once

#include "vim/blocks.h"
#include "vim/scratch.h"
#include "vim/structs.h"

#include <stdbool.h>
#include <stdint.h>

/// `reg` is zero if nobody said one. `count` is how many times a shift goes, in Visual mode.
bool bk_vim_operate(bk_vim_window *window, bk_vim_operator op, const bk_vim_region *region,
    uint32_t reg, uint32_t count);

bool bk_vim_delete(bk_vim_window *window, const bk_vim_region *region, uint32_t reg);

/// Keeps in the registers what is going to be deleted. False if it does not fit, and then nothing
/// is.
bool bk_vim_delete_keep(bk_vim_window *window, const bk_vim_region *region, uint32_t reg);
bool bk_vim_yank(bk_vim_window *window, const bk_vim_region *region, uint32_t reg);

/// Some lines, from the start of the first one to the end of the last.
bk_vim_region bk_vim_region_lines(uint32_t first, uint32_t last);

/// The bytes of a region of letters. Both are the same if it is empty.
void bk_vim_region_bytes(
    const bk_vim_window *window, const bk_vim_region *region, uint32_t *start, uint32_t *end);

/// The columns of a block. With `$`, the last one is where the longest line ends, after its last
/// letter: every line ends before the block does.
void bk_vim_region_columns(
    const bk_vim_window *window, const bk_vim_region *region, uint32_t *left, uint32_t *right);

/// `[ and `] at the first and the last corner of a block.
void bk_vim_block_marks(const bk_vim_window *window, const bk_vim_region *region);

/// The letters of a row that are in a block, for a line that has them.
bk_vim_block bk_vim_region_block(const bk_vim_window *window, uint32_t left, uint32_t right);

// The indentation.

uint32_t bk_vim_indent_columns(bk_vim_text line, uint32_t tab_size);
void bk_vim_indent_write(const bk_vim_window *window, bk_vim_build *build, uint32_t columns);

/// `'shiftwidth'`, which is the size of a tab if it is zero.
uint32_t bk_vim_shift_width(const bk_vim_window *window);

/// `is_left` for `<`. `amount` is how many times.
bool bk_vim_shift(
    bk_vim_window *window, uint32_t first, uint32_t last, bool is_left, uint32_t amount);

/// `3 lines >ed 2 times`, if they are more than `'report'`.
void bk_vim_shift_say(bk_vim_window *window, uint32_t lines, bool is_left, uint32_t amount);

bool bk_vim_shift_block(
    bk_vim_window *window, const bk_vim_region *region, bool is_left, uint32_t amount);

/// `beginline(BL_SOL)`: the column where a motion by lines leaves the cursor, with the column that
/// was wanted.
uint32_t bk_vim_line_column(const bk_vim_window *window, uint32_t row, uint32_t want);

/// With `'nostartofline'`, an operator on lines goes back to the column where it was.
void bk_vim_old_column(bk_vim_window *window, const bk_vim_region *region);

// The commands without a region.

bool bk_vim_tilde(bk_vim_window *window, uint32_t count);
bool bk_vim_replace_letters(bk_vim_window *window, const bk_vim_letter *letter, uint32_t count);

/// Whether the Tab of `r` goes by `'expandtab'` or `'smarttab'`. Then it is not a letter but a key,
/// and the other function types it in Replace mode. A tab after CTRL-V is always a letter.
bool bk_vim_replace_has_tabs(const bk_vim_window *window);
bool bk_vim_replace_with_tabs(bk_vim_window *window, uint32_t count);
bool bk_vim_replace_region(
    bk_vim_window *window, const bk_vim_region *region, const bk_vim_letter *letter);
bool bk_vim_join(bk_vim_window *window, uint32_t row, uint32_t count, bool adds_spaces);
/// `J` and `gJ`, with the count that was typed. It has to end with `bk_vim_changed`.
bool bk_vim_join_here(bk_vim_window *window, bool adds_spaces);

/// How many spaces `J` puts after a row, which has its own text from a column on. `next` is the
/// first letter that goes there, or BK_VIM_NOWHERE.
uint32_t bk_vim_join_spaces(
    const bk_vim_window *window, uint32_t row, uint32_t from, uint32_t next);

/// CTRL-A and CTRL-X, and the same over a region.
bool bk_vim_add(bk_vim_window *window, int64_t amount);
bool bk_vim_add_region(
    bk_vim_window *window, const bk_vim_region *region, int64_t amount, bool grows);

/// `count` steps. With fewer there is a message, and it is also false if `rings`: `u` and CTRL-R
/// end the mapping that has them, and `g-`, `g+` and the commands do not. False if one has to wait,
/// or does not fit.
bool bk_vim_undo(bk_vim_window *window, uint32_t count, bool is_redo, bool rings);

/// `curswant`: the column that `j` and `k` want. It is measured again if the cursor moved.
uint32_t bk_vim_want(bk_vim_window *window);

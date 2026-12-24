// A block, line by line: which letters of each one are between two columns of the screen, and what
// is left of a tab or a wide letter that the block cuts. It is `block_prep` of Vim, and what its
// operators do with it.
#pragma once

#include "vim/scratch.h"
#include "vim/structs.h"

#include <stdbool.h>
#include <stdint.h>

typedef enum bk_vim_block_use {
    BK_VIM_BLOCK_YANK,
    BK_VIM_BLOCK_DELETE,
    BK_VIM_BLOCK_REPLACE,
    BK_VIM_BLOCK_LEFT,
    BK_VIM_BLOCK_RIGHT,
} bk_vim_block_use;

/// `struct block_def`. Both columns are inside of the block.
typedef struct bk_vim_block {
    uint32_t left;
    uint32_t right;
    uint32_t tab_size;
    uint32_t spaces_before;
    uint32_t spaces_after;
    uint32_t start; // The letters that are in it.
    uint32_t bytes;
    uint32_t column_start; // The columns where they start and end.
    uint32_t column_end;
    uint32_t blank_columns; // Just before it.
    uint32_t blanks;
    uint32_t first_columns; // Of the letter before it.
    bool is_short;          // The line ends before the block does.
} bk_vim_block;

/// `left`, `right` and `tab_size` are given.
void bk_vim_block_find(bk_vim_block *block, bk_vim_text line, bk_vim_block_use use);

/// What a register gets of the line.
void bk_vim_block_yank(bk_vim_build *build, bk_vim_text line, const bk_vim_block *block);

// The line as it is after an operator. False if it does not change.

bool bk_vim_block_delete(bk_vim_build *build, bk_vim_text line, const bk_vim_block *block);

/// `columns` is how many the letter takes.
bool bk_vim_block_replace(
    bk_vim_build *build, bk_vim_text line, bk_vim_block *block, uint32_t letter, uint32_t columns);

typedef struct bk_vim_block_shift {
    uint32_t columns;
    bool is_left;
    bool expands_tab;
} bk_vim_block_shift;

bool bk_vim_block_move(
    bk_vim_build *build, bk_vim_text line, bk_vim_block *block, const bk_vim_block_shift *shift);

// Comments put and taken away line by line, as `gc` of Neovim, with `'commentstring'`.
#pragma once

#include "vim/scratch.h"
#include "vim/structs.h"

#include <stdbool.h>
#include <stdint.h>

bool bk_vim_comment_region(bk_vim_window *window, const bk_vim_region *region);

/// `gcc`.
bool bk_vim_comment_lines(bk_vim_window *window, uint32_t count);

/// Where a row goes on after its `//`, or after the `/*` or `*` of the other ones, if the row
/// before ends in a comment too. Zero if not, and without `j` in `'formatoptions'`. `J` leaves the
/// sign out.
uint32_t bk_vim_comment_joined(const bk_vim_window *window, uint32_t row);

/// Whether the language has the comments of C. As in Vim, one of `//` and `/*` says that it has
/// both.
bool bk_vim_comment_is_c(const bk_vim_window *window);

// A comment that goes on in another line. Its line has to start with the sign, and it ends at the
// column of `place`, as after a line break there. Without a language that has comments up to the
// end of their line, nothing is one.

typedef enum bk_vim_comment {
    BK_VIM_COMMENT_NONE,    // It is a line as any other, and nothing was written.
    BK_VIM_COMMENT_GOES_ON, // The next line has the sign too.
    BK_VIM_COMMENT_ENDS,    // The next line is after it, with the indentation of where it started.
} bk_vim_comment;

/// How many bytes are before the text of a comment, with the blanks, or zero.
uint32_t bk_vim_comment_size(const bk_vim_window *window, bk_vim_place place);

/// The parts of a comment that a line may start with, or end inside of.
typedef enum bk_vim_comment_sign {
    BK_VIM_SIGN_NONE,
    BK_VIM_SIGN_LINE,   // Up to the end of its line.
    BK_VIM_SIGN_START,  // `/*`, of many lines.
    BK_VIM_SIGN_MIDDLE, // `*`
    BK_VIM_SIGN_END,
} bk_vim_comment_sign;

typedef struct bk_vim_comment_row {
    bk_vim_comment_sign sign;
    uint32_t text; // Where it starts, after the sign and its blanks.
} bk_vim_comment_row;

/// What a row starts with.
bk_vim_comment_row bk_vim_comment_of(const bk_vim_window *window, uint32_t row);

/// Whether a row is of the same text as the one before, for `gw`: both have the same sign or none,
/// or its `//` goes on the comment that the row before has after its code.
bool bk_vim_comment_follows(const bk_vim_window *window, uint32_t row, bk_vim_comment_sign before,
    bk_vim_comment_sign sign);

/// Whether a comment of many lines, which the line starts with, ends after a column.
bool bk_vim_comment_closes(const bk_vim_window *window, bk_vim_place place, uint32_t from);

/// Writes what the line after the break starts with.
bk_vim_comment bk_vim_comment_next(
    const bk_vim_window *window, bk_vim_place place, bk_vim_build *build);

/// The same for a line that goes in over another one. False if that one is not of a comment.
bool bk_vim_comment_above(const bk_vim_window *window, uint32_t row, bk_vim_build *build);

/// Where the `*` ends that is all that the line has up to a place, or zero: a `/` there ends the
/// comment.
uint32_t bk_vim_comment_star(const bk_vim_window *window, bk_vim_place place);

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

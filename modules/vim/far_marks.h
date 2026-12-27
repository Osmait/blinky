// The marks `A` to `Z`, which go from one file to another: the `namedfm` of Vim. While a document
// has a window its marks are in its buffer, next to the small ones, and go with the text as they
// do. When its last window closes they are kept here as a line and a column of a file, whose name
// the app said, and they go back to a document when the app says that it is of that file.
#pragma once

#include "vim/scratch.h"
#include "vim/structs.h"

#include <stdbool.h>
#include <stdint.h>

/// A mark of another document, or of a file without a window.
typedef struct bk_vim_far_place {
    uint32_t row;
    uint32_t column;       // Where the mark is.
    uint32_t column_first; // Where `'A` goes: the first letter of the line that is not blank.
    bk_vim_text file;      // It is empty if the app said no name.
} bk_vim_far_place;

/// Whether a letter is of one of them.
bool bk_vim_far_is(uint32_t letter);

/// Where the mark of a letter is, if it is not in the document of the window.
bool bk_vim_far_find(const bk_vim_window *window, uint32_t letter, bk_vim_far_place *place);

/// The mark goes away wherever it is.
void bk_vim_far_forget(struct blk_vim *vim, uint32_t letter);

/// `` `A `` and `'A` when the mark is not in the document of the window: the app is asked to show
/// the file. False if there is no such mark, or if an operator waits, and it is said.
bool bk_vim_far_go(bk_vim_window *window, uint32_t letter, bool is_line);

/// The last window of a document closes.
void bk_vim_far_leave(const bk_vim_window *window);

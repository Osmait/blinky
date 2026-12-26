// The marks of the lines that go away, and the ones that an undo gives back: `mark_adjust` of Vim,
// and the marks that it keeps in each step of undo.
#pragma once

#include "vim/structs.h"

#include <stdbool.h>
#include <stdint.h>

/// Before a command takes these rows out. The next `bk_vim_edits_apply` forgets the marks that are
/// in them: the ones of a letter, `^ and `'. The others stay in the line that is left.
void bk_vim_marks_leave(bk_vim_window *window, uint32_t row_first, uint32_t row_last);

/// The same for the next `count` lines of a `:g`.
void bk_vim_marks_leave_each(bk_vim_window *window, const bk_vim_frame *frame, uint32_t count);

/// After the edits, or without them.
void bk_vim_marks_left(bk_vim_window *window, bool is_done);

/// Where each letter is, before the first edit of a step, and what keeps it when it is done.
bk_vim_undo_marks bk_vim_marks_now(const bk_vim_window *window);
void bk_vim_marks_keep(const bk_vim_window *window, const bk_vim_undo_marks *marks);

/// The line of a letter, moved with the changes of an undo.
typedef struct bk_vim_mark_line {
    int64_t row;
    int64_t start;
    int64_t end; // Without its line break.
    int64_t column;
    bool is_known; // It is not one that changed in part.
    bool is_gone;
} bk_vim_mark_line;

typedef struct bk_vim_marks_undo {
    bk_vim_undo_marks before;
    bk_vim_mark_line lines[BK_VIM_MARKS];
    bool has_any;
} bk_vim_marks_undo;

/// Around an undo or a redo. The letters go where they were on the other side of the step. The ones
/// that somebody set since then go with their lines, and away with them. After a step that is too
/// old, or if others wrote in the text, all of them go with their lines and none comes back.
void bk_vim_marks_undo_open(const bk_vim_window *window, bk_vim_marks_undo *undo);
void bk_vim_marks_undo_done(bk_vim_window *window, bk_vim_marks_undo *undo, uint32_t tag);

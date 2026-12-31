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

/// The line of a mark, moved with the changes of an undo.
typedef struct bk_vim_mark_line {
    int64_t row;
    int64_t start;
    int64_t end; // Without its line break.
    int64_t column;
    bool is_known; // It is not one that changed in part.
    bool is_gone;
    bool is_taken; // Its line went in a change that left another number of them.
} bk_vim_mark_line;

/// What an undo does with a mark whose line it takes away.
typedef enum bk_vim_mark_lost {
    BK_VIM_MARK_WITH_TEXT, // It goes to where its line was.
    BK_VIM_MARK_LEAVES,    // Nobody set it: `''` is the one before then.
    BK_VIM_MARK_STAYS,     // In that line and column, which are now of another text.
} bk_vim_mark_lost;

/// A mark that is of no letter: `` `^ `` and the ones of the jumps.
typedef struct bk_vim_mark_other {
    bk_vim_mark *mark;
    bk_vim_mark_lost lost;
    bk_vim_mark_line line;
} bk_vim_mark_other;

typedef struct bk_vim_marks_undo {
    bk_vim_undo_marks before;
    bk_vim_mark_line lines[BK_VIM_MARKS];
    bk_vim_mark_other *others; // In the room of the key. Without room there are none.
    uint32_t others_count;
    bool has_any;
    bk_vim_visual area; // What `gv` selects after the step, if it is set.
} bk_vim_marks_undo;

/// Around an undo or a redo. The letters go where they were on the other side of the step. The ones
/// that somebody set since then go with their lines, and away with them. After a step that is too
/// old, or if others wrote in the text, all of them go with their lines and none comes back. They
/// keep their column if only letters of their line changed, as `` `^ `` and the jumps do.
void bk_vim_marks_undo_open(bk_vim_window *window, bk_vim_marks_undo *undo);
void bk_vim_marks_undo_done(bk_vim_window *window, bk_vim_marks_undo *undo, uint32_t tag);

/// The area of `gv` is the one of the other side too, also if somebody selected another one since
/// then. It goes after the marks that follow lines that were moved, for it follows none.
void bk_vim_marks_undo_area(bk_vim_window *window, const bk_vim_marks_undo *undo);

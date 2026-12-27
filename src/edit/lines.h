// The actions of `linesOperations` and `caretOperations` of Monaco: copying, moving, sorting,
// reversing, deleting and joining lines, and moving letters.

#pragma once

#include "edit/editor.h"

/// Runs one of the commands from BK_DO_COPY_LINES to BK_DO_TRANSPOSE_LETTERS.
bk_done bk_lines_do(bk_editor *editor, const bk_do *command);

/// `executeEdits` of Monaco, between two stops of undo. After this call, the edits go to the
/// last command of the executor, and the selections after them to the new cursors of
/// `editor->cursors`, in the text after. With no new cursors, each cursor goes where its anchors
/// go.
void bk_lines_edits_start(bk_editor *editor);

/// The cursors in the order of their selections, as `Range.compareRangesUsingStarts`, in the first
/// half of `editor->cursor_order`. The second half is free after it.
const uint32_t *bk_lines_cursors_in_order(bk_editor *editor);

/// The last line that an action on whole lines takes: not the one where the selection only ends,
/// before its first letter.
uint32_t bk_lines_last_taken(bk_selection selection);

/// The cursors in the order of their places, line and then column, the same way.
const uint32_t *bk_lines_places_in_order(bk_editor *editor);

/// Runs the edits. With `is_units`, the columns of the new cursors count units of UTF-16.
bk_done bk_lines_edits_end(bk_editor *editor, bool is_units);

// `executeEdits` of the editor of Monaco: edits that the app gives, in places of the text, which go
// to the document through `pushEditOperations`, in the group of undo that is open.

#pragma once

#include "edit/editor.h"

#include <stdbool.h>

/// BK_INVALID if two edits overlap or a place is not one of the text, and nothing changes.
/// BK_NOTHING_TO_DO if they change nothing: the selections given still go to the cursors.
bk_done bk_edits_do(bk_editor *editor, const bk_do *command);

/// The same with edits that are already in the executor: the first cursor has them, and each
/// other cursor has a command without edits. The selections of `command` go to the cursors after.
bk_done bk_edits_run(bk_editor *editor, const bk_do *command);

/// `replace` and `replaceAll` of find: one command of the first cursor, in a group of undo of its
/// own.
bk_done bk_edits_replace(bk_editor *editor, const bk_do *command);

typedef struct bk_edits_ran {
    bool has_edited;
    bool is_mine; // The group of undo of the edits is one that this editor opened.
} bk_edits_ran;

/// `pushEditOperations` with the edits that are in the executor, as commands of the first cursors.
/// The other cursors get one without edits.
/// The cursors stay where they were, and the group of undo does not know where they go.
bk_done bk_edits_apply(bk_editor *editor, bk_edits_ran *ran);

/// The next cursors of the editor become the cursors after those edits, also for undo.
void bk_edits_take(bk_editor *editor, const bk_edits_ran *ran, bk_done *done);

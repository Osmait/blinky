// `executeEdits` of the editor of Monaco: edits that the app gives, in places of the text, which go
// to the document through `pushEditOperations`, in the group of undo that is open.

#pragma once

#include "edit/editor.h"

/// BK_INVALID if two edits overlap or a place is not one of the text, and nothing changes.
/// BK_NOTHING_TO_DO if they change nothing: the selections given still go to the cursors.
bk_done bk_edits_do(bk_editor *editor, const bk_do *command);

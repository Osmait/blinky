// The mark that a selection may start from, as `SelectionAnchorController` of Monaco: a place that
// follows the text until something selects from it.

#pragma once

#include "edit/editor.h"

/// Runs BK_DO_MARK_SET, BK_DO_MARK_GO, BK_DO_MARK_SELECT and BK_DO_MARK_CANCEL. BK_NOTHING_TO_DO
/// without a mark, and BK_LIMIT_REACHED if the document has no room for one more anchor.
bk_done bk_mark_do(bk_editor *editor, const bk_do *command);

/// Before the editor goes: its anchor goes back to the document.
void bk_mark_end(bk_editor *editor);

// Text that the mouse drags, as `DragAndDropController` of Monaco: a selection goes to another
// place, or is copied there.

#pragma once

#include "edit/editor.h"

/// Runs BK_DO_DROP. BK_NOTHING_TO_DO unless one selection alone has the place where the drag
/// started, or if it is dropped on itself.
bk_done bk_drop_do(bk_editor *editor, const bk_do *command);

/// Runs BK_DO_DROP_NOTHING: the selections with `spot` become a cursor there, or the primary one
/// goes up to it with `is_selecting`. It only moves cursors.
bk_done bk_drop_nothing(bk_editor *editor, const bk_do *command);

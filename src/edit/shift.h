// Tab, Outdent and Indent, as `TabOperation` and `ShiftCommand` of Monaco.
#pragma once

#include "edit/editor.h"

/// Runs BK_DO_TAB, BK_DO_OUTDENT or BK_DO_INDENT.
bk_done bk_shift_do(bk_editor *editor, const bk_do *command);

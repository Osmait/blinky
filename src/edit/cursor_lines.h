// The commands of `multicursor.ts` that make cursors in other lines, or go from one cursor to the
// next one.
#pragma once

#include "edit/cursors.h"
#include "edit/editor.h"
#include "edit/moves.h"

/// Writes the cursors that a command leaves in the next list, from BK_DO_ADD_LINE_ENDS to
/// BK_DO_PREVIOUS_CURSOR. The ones that do not fit are the farthest ones, and they are counted.
void bk_cursor_lines_do(bk_cursors *cursors, const bk_moves *moves, bk_do_kind kind);

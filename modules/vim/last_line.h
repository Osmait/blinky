// `U`: the last line that was changed, as it was before all of its changes.
//
// Vim saves a line before the first command that changes it alone, and forgets it when a line is
// taken out or opened. A command of several lines saves none, so the one of before stays.
#pragma once

#include "vim/edits.h"
#include "vim/structs.h"

#include <stdbool.h>

/// Before the edits of a command: keeps the line that they change, if it is another one.
void bk_vim_last_line_keep(bk_vim_window *window, const bk_vim_edits *edits);

/// An operator with nothing under it, as `x` in an empty line: Vim keeps its line too, and `U` does
/// nothing to the one of before.
void bk_vim_last_line_here(bk_vim_window *window, bk_vim_place place);

/// `U` does nothing until the next change: after `dd`, `o`, Enter, `:m` or `:t`.
void bk_vim_last_line_forget(bk_vim_window *window);

/// The keys changed the text, which had that version before.
void bk_vim_last_line_wrote(bk_vim_window *window, uint64_t before);

/// After the last changes of the app, or of another person. One that adds or takes lines away
/// forgets it, for the row may be another line now. So does one in that line, for `U` would take it
/// away too, unless `is_accepted`: it is of who types here. There is one, with changes after it.
void bk_vim_last_line_follow(bk_vim_window *window, bool is_accepted);

/// `U`. The line of now is the one that the next `U` puts back. False if there is none.
bool bk_vim_last_line_back(bk_vim_window *window);

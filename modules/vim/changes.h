// The places that changed in a text, for `g;`, `g,` and `:changes`: `b_changelist` of Vim. They are
// marks as the ones of the jumps, and go with the text in the same way. The list is of the
// document, and each window has its place in it.
#pragma once

#include "vim/structs.h"

#include <stdbool.h>
#include <stdint.h>

/// A change ended at a place. `tag` is of its step of undo, or zero for an undo or a redo, which
/// open none. The first change of a step far from the last one is one more, and any other one takes
/// the place of the last one.
void bk_vim_changes_add(bk_vim_window *window, uint32_t place, uint32_t tag);

/// Where `g;` and `g,` go. False if there are no more on that side, and it is said.
bool bk_vim_changes_go(bk_vim_window *window, uint32_t count, bool is_back, uint32_t *place);

/// `:changes`.
void bk_vim_changes_say(bk_vim_window *window);

/// The last window of the document closes.
void bk_vim_changes_clear(bk_vim_window *window);

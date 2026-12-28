// The places of a snippet that is open while Vim inserts. The editor has a cursor or a selection in
// each one, and Vim has one cursor, so the keys that write there are of the editor.
#pragma once

#include "vim/scratch.h"
#include "vim/structs.h"

#include <stdbool.h>
#include <stdint.h>

/// Whether the insert goes on in the places of a snippet.
bool bk_vim_places_are_open(const bk_vim_window *window);

/// A key that writes in the places, or that goes to the next one. With `*is_done` false it is a
/// key as any other, and nothing changed. False if there is no room.
bool bk_vim_places_key(bk_vim_window *window, uint32_t key, bool *is_done);

/// The same with a text that is pasted, or with the one of a register.
bool bk_vim_places_text(bk_vim_window *window, bk_vim_text text, bool *is_done);

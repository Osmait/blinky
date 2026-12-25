// A window and its editor: what the app changed by itself, and the selection that the editor shows.
#pragma once

#include "vim/structs.h"

#include <stdbool.h>
#include <stdint.h>

/// The app told it that something changed.
typedef struct bk_vim_told {
    bool is_told; // It is the only thing that the call does.
    bool is_jump;
    bool has_edits; // The text is another one too. `bk_vim_follow` knows it by itself.
} bk_vim_told;

/// Before a key: the text and the selection may be others.
void bk_vim_follow(bk_vim_window *window, bk_vim_told told);

/// After an undo or a redo in a window: the other ones of its document go with the text.
void bk_vim_follow_others(bk_vim_window *window);

/// After the keys: the editor shows the cursor or the area.
void bk_vim_show(bk_vim_window *window);

/// The app is told if the mode, or something else of the state, is another one.
void bk_vim_tell(bk_vim_window *window);

/// BLK_VIM_STATE_..., as they are now.
uint32_t bk_vim_state_flags(const bk_vim_window *window);

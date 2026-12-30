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

/// After each key or text: if the editor wrote it in the places of a snippet, the cursor goes
/// there.
void bk_vim_follow_places(bk_vim_window *window);

/// After an undo or a redo in a window: the other ones of its document go with the text, if they
/// had seen the one of `before`.
void bk_vim_follow_others(bk_vim_window *window, uint64_t before);

/// The places of the text that a window remembers, but for the ones that need more than to go with
/// it. The first ones are the ends of the area of Visual mode, whose letters stay in it.
#define BK_VIM_PLACES 11U
#define BK_VIM_PLACES_AREA 2U
void bk_vim_window_places(bk_vim_window *window, uint32_t *places[BK_VIM_PLACES]);

/// Where the selection that a window shows is after an edit: before what was written there, or
/// after it.
typedef struct bk_vim_sides {
    uint32_t anchor[2];
    uint32_t cursor[2];
    bool is_cursor; // The one of the window was the one of the editor.
} bk_vim_sides;

/// After an edit of another window. The editor chose a side for its selection, and the cursor goes
/// there. If it is in no side, the app selected something, and the next key sees it.
void bk_vim_follow_editor(bk_vim_window *window, const bk_vim_sides *sides);

/// After the keys: the editor shows the cursor or the area.
void bk_vim_show(bk_vim_window *window);

/// Whether nobody moved the cursor of the editor since then, but the edits that took it along.
/// Without room for its anchors, only if there were no edits.
bool bk_vim_follow_is_still(const bk_vim_window *window);

/// The window closes, or another cursor is shown.
void bk_vim_follow_leave(bk_vim_window *window);

/// The app is told if the mode, or something else of the state, is another one.
void bk_vim_tell(bk_vim_window *window);

/// BLK_VIM_STATE_..., as they are now.
uint32_t bk_vim_state_flags(const bk_vim_window *window);

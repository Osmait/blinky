// When the document has no room. A command that does not fit is not done: all is as it was before
// its key, the app gets a request with how much to reserve, and after the answer the same key is
// done again.
//
// What can be done again is a unit: a key, a line of `:g` or of `:normal`, a command between two
// `|`, or a text. The document is asked once in each one, before its first edit, for that edit and
// for a few more. After the first edit there is no way back.
#pragma once

#include "vim/structs.h"

#include "blinky.h"

#include <stdbool.h>
#include <stdint.h>

/// Keeps what a unit may change before its first edit. `key` was taken from the ones that wait, or
/// it is NULL: then the last frame is what does it again.
void bk_vim_room_open(bk_vim_window *window, const bk_vim_typed *key);

/// True if the unit had no room: it is as if it had never started, and the app has a request.
bool bk_vim_room_close(bk_vim_window *window);

/// Before the last pattern changes: a unit that starts again needs the one of before, as `//;/o`.
void bk_vim_room_keep_pattern(struct blk_vim *vim);

/// After a unit that was refused, or did not fit in the room of a key, and changed nothing: the
/// cursor goes back too.
void bk_vim_room_go_back(bk_vim_window *window);

/// Before the edits of a change that goes on with the step of undo of the one before: if they have
/// no place there, they start another one.
void bk_vim_room_step(bk_vim_window *window, uint64_t edits);

/// For a command that makes several edits, or writes a register before: asks for all of them. False
/// if there is no room, and then the command ends there.
bool bk_vim_room_ask(bk_vim_window *window, uint64_t edits, uint64_t bytes);

/// The same for an edit that is known, which is asked by itself if nobody did it.
bool bk_vim_room_fits(bk_vim_window *window, const blk_command *command);

/// The flags that the next edit needs: the oldest undo only goes away if the app has no more room,
/// or in the middle of a command.
uint32_t bk_vim_room_flags(const bk_vim_window *window);

/// What the document said to an edit, an undo or a redo.
void bk_vim_room_said(bk_vim_window *window, blk_result result, const blk_answer *answer);

typedef enum bk_vim_room_undo {
    BK_VIM_UNDO_FITS,
    BK_VIM_UNDO_WAITS, // The key is done again after the answer, or it was refused.
    BK_VIM_UNDO_LATER, // There was another step before: the rest has to be another key.
} bk_vim_room_undo;

bk_vim_room_undo bk_vim_room_ask_undo(bk_vim_window *window, bool is_redo);

/// Whether the app gave the clipboard that a unit needs before it changes anything. If not, the
/// command ends there: all is as before its unit, which is done again after the answer. When the
/// app refuses it, nothing is done again.
bool bk_vim_room_has_clipboard(bk_vim_window *window, uint32_t reg);
void bk_vim_room_refuse_clipboard(struct blk_vim *vim);

/// The app answered. With `is_last` it has no more room, and the unit does what it can without it.
void bk_vim_room_answered(struct blk_vim *vim, bool is_last);

/// Whether the keys may change the text: not in an editor that is read-only. Every door to the
/// document asks it: an edit, an undo, a snippet, and an insert that starts. If not, what asked
/// ends there, as when there is no room.
bool bk_vim_room_may_write(bk_vim_window *window);

/// At the end of a unit, whether it ended because of that. It failed then, as a motion that goes
/// nowhere does, and says so. It is not for a lack of room.
bool bk_vim_room_refused(bk_vim_window *window);

/// Says why a command did not fit.
void bk_vim_room_explain(bk_vim_window *window);

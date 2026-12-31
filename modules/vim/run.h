// The loop that does the keys that wait, one by one, with the mappings. Nothing calls itself: a
// macro, a mapping, `:normal` and `:g` only leave keys, or a frame, for this loop.
#pragma once

#include "blinky.h"
#include "vim/structs.h"

#include <stdbool.h>
#include <stdint.h>

/// Before a call of the app does something: the room of the key and of the events that were taken
/// is free again, and the window sees what the app changed by itself. How many keys may be done
/// starts again.
void bk_vim_run_start(bk_vim_window *window, uint64_t time_ms);

/// The same before an answer of the app, or the end of a wait. Nobody typed a key: the ones of
/// before go on, and how many of them were done is not forgotten.
void bk_vim_run_resume(bk_vim_window *window, uint64_t time_ms);

/// Does the keys that wait, until there are none, a mapping may need one more or the app has to
/// answer. With `is_late`, a mapping does not wait more.
void bk_vim_run(struct blk_vim *vim, bool is_late);

/// Tells the editor and the app how it all is after a call, and says if there was room for it.
blk_result bk_vim_run_end(bk_vim_window *window);

/// The same when the app says that something changed. If the cursor `is_still` where the text took
/// it, the screen stays too: who scrolled away is reading there.
blk_result bk_vim_run_end_told(bk_vim_window *window, bool is_still);

/// The next key of what goes on now, which stays there, or BK_VIM_NOWHERE.
uint32_t bk_vim_run_next(const struct blk_vim *vim);

/// One key more. False if a call of the app did too many: a macro that calls itself. Then all the
/// keys that wait are gone.
bool bk_vim_run_spend(bk_vim_window *window);

/// The command failed: it rings, what was typed of it is forgotten, and so are the keys that
/// nobody typed.
void bk_vim_run_abort(bk_vim_window *window);

/// The app could not do the command that waited for its answer: what is left of its line and the
/// `:g` around it end, as when a command of here fails.
void bk_vim_run_refuse(bk_vim_window *window, const bk_vim_blocked *blocked);

/// Ends the changes that a command left open, as one that failed does. The ones of an insert, or of
/// a `:g` or a `:normal` around it, stay.
void bk_vim_run_finish(bk_vim_window *window);

/// Forgets the keys that wait, what the app has to answer and the commands around them, of
/// whichever window they are.
void bk_vim_run_forget_all(struct blk_vim *vim);

/// Whatever is open in a window ends there, as Escape does.
void bk_vim_run_to_normal(bk_vim_window *window);

/// The app shows `next` by now: the keys that wait, what is left of the commands around them and an
/// insert go on there, and all that was open in the other window ends.
void bk_vim_run_go(bk_vim_window *window, bk_vim_window *next);

/// Which mappings are good in the state of a window. Zero is none.
uint32_t bk_vim_run_map_mode(const bk_vim_window *window);

/// The keys that asked for a clipboard are not done again when the app answers. If it was CTRL-R,
/// it does not wait for a name any more.
void bk_vim_run_forget_asked(bk_vim_window *window);

/// What was typed in an insert is not written again for its count: the app ended it, or moved its
/// cursor, while it waited for room in the middle of that. With `ends`, the insert is still open
/// and ends there, as its Escape was typed already.
void bk_vim_run_forget_repeat(bk_vim_window *window, bool ends);

/// The question of `:s` ends with what it had done, and so do the commands around it: the text that
/// it asked about changed.
void bk_vim_run_forget_question(bk_vim_window *window);

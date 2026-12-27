// Normal mode, and what waits for a motion: the commands, key by key.
#pragma once

#include "vim/structs.h"
#include "vim/targets.h"

#include <stdbool.h>
#include <stdint.h>

/// A key of Normal or Visual mode. False if the command failed.
bool bk_vim_normal_key(bk_vim_window *window, uint32_t key, bool is_typed);

/// A key that does nothing here. The app may use it, if a person typed it and it is alone.
bool bk_vim_normal_unused(bk_vim_window *window, bool is_typed);

/// The motion of a command was found: the cursor goes there, or the operator that waits does its
/// work up to there.
bool bk_vim_motion_done(bk_vim_window *window, const bk_vim_target *target);

/// The operator that waits, over an object, or over the match of `gn`.
bool bk_vim_operate_pending(bk_vim_window *window, const bk_vim_region *region);

/// `dd` and the others: some lines from the one of the cursor on.
bool bk_vim_operate_lines(bk_vim_window *window, bk_vim_operator op, uint32_t count);

/// A command that changes the text ended, well or not. If it was well, `.` does it again.
bool bk_vim_changed(bk_vim_window *window, bool is_done);

/// The same for one that changes nothing.
bool bk_vim_ended(bk_vim_window *window, bool is_done);

/// The key after `g`, `z`, `Z`, `[` or `]`.
bool bk_vim_prefixed_key(bk_vim_window *window, uint32_t prefix, uint32_t key);

/// Whether a key moves the view, and not only the cursor.
bool bk_vim_key_is_scroll(uint32_t key);

/// CTRL-E, CTRL-D, CTRL-F and the others that move the screen. False if it is another key, and
/// then `is_done` says nothing.
bool bk_vim_scroll_key(bk_vim_window *window, uint32_t key, bool *is_done);

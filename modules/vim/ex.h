// The commands of `:`.
#pragma once

#include "blinky.h"
#include "vim/scratch.h"
#include "vim/structs.h"

#include <stdbool.h>
#include <stdint.h>

/// Does a line, or leaves it for the loop if it may have several commands. False if it failed, and
/// the message says why.
bool bk_vim_ex_run(bk_vim_window *window, bk_vim_text line);

/// Leaves a line for the loop of the keys, which does its commands one by one.
bool bk_vim_ex_open(bk_vim_window *window, bk_vim_text line);

/// Whether a line is a `:setlocal` and nothing else.
bool bk_vim_ex_is_set_local(bk_vim_window *window, bk_vim_text line);

/// Does one, and nothing of the command that another window has in its middle. False if it failed,
/// and the message says why.
bool bk_vim_ex_set_local(bk_vim_window *window, bk_vim_text line);

/// Puts a frame over the ones that there are. False if there are too many.
bool bk_vim_frame_push(bk_vim_window *window, bk_vim_frame *frame);

/// Takes the last one away.
void bk_vim_frame_drop(struct blk_vim *vim);

/// Does a line that comes from the keys. If a person typed some of them, it is the one of `@:` once
/// it ends.
bool bk_vim_ex_type(bk_vim_window *window, bk_vim_text line, bool is_typed);

/// A line of the keys ended, whatever it did.
void bk_vim_ex_ended(struct blk_vim *vim);

/// A file, and where it opens.
typedef struct bk_vim_ex_where {
    bk_vim_text file;
    uint32_t line; // From 1 on, or zero.
    uint32_t column;
    bool has_column;
} bk_vim_ex_where;

/// Asks the app for one of its commands, for a key and not for a line.
bool bk_vim_ex_ask_for(bk_vim_window *window, bk_vim_text name, const bk_vim_ex_where *open);

/// `@:`.
bool bk_vim_ex_repeat(bk_vim_window *window, uint32_t count);

typedef enum bk_vim_progress {
    BK_VIM_STEP_AGAIN,
    BK_VIM_STEP_ENDS,  // There are no more lines.
    BK_VIM_STEP_FAILS, // A command failed, and the ones that are left are not done.
} bk_vim_progress;

/// The next key of an insert with a count.
bk_vim_progress bk_vim_insert_again(bk_vim_window *window, bk_vim_frame *frame);

/// The next part of what the last frame does.
bk_vim_progress bk_vim_ex_step(struct blk_vim *vim, bk_vim_frame *frame);

/// What `:map` and `blk_vim_map` do, with both sides in the notation of Vim. `modes` are
/// BK_VIM_MAP_NORMAL and the others.
blk_result bk_vim_map_text(
    struct blk_vim *vim, uint32_t modes, bool can_map, bk_vim_text from, bk_vim_text to);

/// `:unmap`. With `is_own`, a key of Vim itself is the one that goes.
blk_result bk_vim_unmap_text(struct blk_vim *vim, uint32_t modes, bk_vim_text from, bool is_own);

/// A key for the question of `:s///c`.
bool bk_vim_confirm_key(bk_vim_window *window, uint32_t key);

/// The question goes away, and what was changed until now stays.
void bk_vim_confirm_end(bk_vim_window *window);

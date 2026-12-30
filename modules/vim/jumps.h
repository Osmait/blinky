// The marks that a person sets, and the places where the cursor came from.
#pragma once

#include "vim/structs.h"

#include <stdbool.h>
#include <stdint.h>

/// CTRL-O and `''` come back to this place.
void bk_vim_jump_add(bk_vim_window *window, uint32_t place);

/// The cursor was at `place`, before a jump that was added. If it is still there, `''` is what it
/// was before: `mark`. If that was nowhere, for its line was deleted, it stays here, as in Vim.
void bk_vim_jump_check(bk_vim_window *window, uint32_t place, uint32_t mark);

/// CTRL-O and CTRL-I. False if there are not so many.
bool bk_vim_jump_go(bk_vim_window *window, uint32_t count, bool is_back);

/// What a unit that starts again did to them goes away.
void bk_vim_jumps_restore(bk_vim_window *window);

/// Forgets them all, before the window closes.
void bk_vim_jumps_clear(bk_vim_window *window);

/// Where a mark is, by its letter. BK_VIM_NOWHERE if it is not set.
uint32_t bk_vim_letter_mark(const bk_vim_window *window, uint32_t letter);

/// `m`. False if there is no such mark.
bool bk_vim_letter_mark_set(bk_vim_window *window, uint32_t letter, uint32_t place);

/// Something that goes with its line: a mark, or the cursor of another window.
typedef struct bk_vim_follower {
    bk_vim_mark *mark; // NULL if it is a cursor.
    uint32_t *cursor;
    uint32_t place; // Where it will be.
} bk_vim_follower;

typedef struct bk_vim_followers {
    bk_vim_follower *all;
    uint32_t count;
} bk_vim_followers;

/// `mark_adjust` of Vim. An anchor of the document stays where the text was deleted, so this looks
/// where each one will be before the edit, and `bk_vim_followers_go` puts them there after it. The
/// ones of the change itself are not here. False if there is no room.
bool bk_vim_followers_find(
    bk_vim_window *window, const bk_vim_lines_moved *moved, bk_vim_followers *followers);
void bk_vim_followers_go(bk_vim_window *window, const bk_vim_followers *followers);

/// Keeps what a step did if it is all that it did, for its undo.
void bk_vim_moved_keep(const bk_vim_window *window, const bk_vim_lines_moved *moved);

/// What the undo or the redo of a step will move. False if it is too old, or did more than that.
bool bk_vim_moved_of(
    const bk_vim_window *window, uint32_t tag, bool is_redo, bk_vim_lines_moved *moved);

/// The marks of a buffer go, before its document does.
void bk_vim_marks_clear(bk_vim_window *window);

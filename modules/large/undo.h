// Undo and redo of the whole file. The window goes to where the change was, if it is not there.
#pragma once

#include "large/structs.h"

#include <stdbool.h>
#include <stdint.h>

/// What came back, in the document.
typedef struct bk_large_undone {
    uint64_t start;
    uint64_t end;
    bool is_more; // Of the same step, which is not over.
} bk_large_undone;

/// **Reads.** Takes a step out, or puts it back. If something fails in the middle of one, the next
/// call goes on with it.
blk_result bk_large_undo(blk_large *large, bool is_redo, bk_large_undone *undone);

/// Forgets the oldest step, with the text that only it needed. False if there is one only.
bool bk_large_undo_drop(blk_large *large);

/// Forgets the steps that would bring back pages that went away whole, and the ones before them.
void bk_large_undo_forget_gone(blk_large *large);

/// Whether undo would change a page with that number, or bring it back.
bool bk_large_undo_has(const blk_large *large, uint32_t number);

/// Whether redo would take away all of a page with that number.
bool bk_large_undo_takes(const blk_large *large, uint32_t number);

/// Forgets all of them.
void bk_large_undo_clear(blk_large *large);

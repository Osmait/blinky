// What there will be before a place of the text while `:s` goes through it. Its edits are written
// all at once, at the end, and Vim writes each line before it looks at the next one: there a line
// that was joined does not start again, and a look behind sees what was written.
#pragma once

#include "vim/edits.h"
#include "vim/scratch.h"
#include "vim/structs.h"

#include <stdbool.h>
#include <stdint.h>

/// How much of it is kept, at least. It is for one that has more: what is before a place does not
/// need more than a letter for a `^` or a `\<`, but a look behind may go on.
#define BK_VIM_BEHIND_BYTES 1024U

typedef struct bk_vim_behind {
    const bk_vim_edits *edits; // What will be written, in order. NULL if nothing is.
    uint32_t used;             // How many of them are in `bytes`.
    uint32_t place;            // Of the document: up to here it has all.
    uint8_t *bytes;            // Of the scratch, or NULL if it had no room.
    uint32_t size;
    bool is_cut; // There is more before, which has no place.
    bk_vim_before before;
} bk_vim_behind;

/// For the edits of a command, which has none yet.
bk_vim_behind bk_vim_behind_open(const bk_vim_window *window, const bk_vim_edits *edits);

/// What there will be before a place, which is not before the one of the last time nor inside of an
/// edit. It is valid until the next time. Without room it is not whole, and the scratch says it.
const bk_vim_before *bk_vim_behind_at(
    const bk_vim_window *window, bk_vim_behind *behind, uint32_t place);

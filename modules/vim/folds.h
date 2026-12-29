// What is folded, as the operations by lines see it: a line that has a row, and the ones without
// rows that go after it. Without a view, or if nobody knows yet where the lines are, each line is
// alone.
#pragma once

#include "vim/structs.h"

#include <stdbool.h>
#include <stdint.h>

typedef struct bk_vim_fold {
    uint32_t first; // The one that is seen.
    uint32_t last;
} bk_vim_fold;

/// The one that has a line, which is only that line if nothing is folded there.
bk_vim_fold bk_vim_fold_of(const bk_vim_window *window, uint32_t row);

/// Whether a line is the last one of a closed fold, with a line below. What goes after it is
/// written before that one: a fold of the app grows with what is written at its end, and then it
/// opens.
bool bk_vim_fold_ends(const bk_vim_window *window, uint32_t row);

/// Goes down or up some lines that are seen, or to the last or the first one if there are not so
/// many. False if there is none that way.
bool bk_vim_fold_down(const bk_vim_window *window, uint32_t count, uint32_t *row);
bool bk_vim_fold_up(const bk_vim_window *window, uint32_t count, uint32_t *row);

/// Some lines that are seen, from the one of the cursor, with what is folded in them: the ones of
/// `3dd`. False if the cursor is in the last one and there should be more.
bool bk_vim_fold_lines(const bk_vim_window *window, uint32_t count, bk_vim_fold *lines);

/// A selection of lines has all of what is folded where it starts and where it ends.
void bk_vim_fold_select(bk_vim_window *window);

// What surrounds a text: brackets and quotes that are put, taken away and changed.
#pragma once

#include "vim/scratch.h"
#include "vim/structs.h"

#include <stdbool.h>
#include <stdint.h>

/// Two letters around a text, with a space inside of each one or not.
typedef struct bk_vim_pair {
    uint8_t opens;
    uint8_t closes;
    bool has_spaces;
} bk_vim_pair;

/// Keeps a region until the letter comes. `is_special` is for the lines of Visual mode, which
/// `surround.vim` also shifts.
bool bk_vim_surround_region(bk_vim_window *window, const bk_vim_region *region, bool is_special);

/// The text of some lines from the one of the cursor on, without the blanks around it.
bool bk_vim_surround_lines(bk_vim_window *window);

/// The letter of a pair, or of the one that is changed. It waits for one more, or does it.
bool bk_vim_surround_letter(bk_vim_window *window, uint32_t key);

// The rules of `surround.vim`, with `'surroundstyle'`.

/// `s:wrap`: the text between the pair. Lines have it in lines of its own, with their indentation.
bk_vim_text bk_vim_surround_wrap(bk_vim_window *window, bk_vim_text text, const bk_vim_pair *pair,
    bool is_lines, bool is_special);

/// `s:dosurround`: takes the pair of a letter away, and puts another one if it is not NULL. It
/// does it with the same commands, so the registers and `.` are as the plugin leaves them.
bool bk_vim_surround_again(
    bk_vim_window *window, uint32_t letter, const bk_vim_pair *pair, uint32_t count);

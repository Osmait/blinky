// A place that goes through the text letter by letter, as `inc` and `dec` of Vim, and the motions
// by words, which are made of it. It may be at the end of a line, where Vim has its NUL.
#pragma once

#include "vim/scratch.h"
#include "vim/structs.h"

#include <stdbool.h>
#include <stdint.h>

typedef struct bk_vim_walk {
    const bk_vim_window *window;
    bk_vim_place at;
    bk_vim_text line;
    bool is_big; // WORDS, and not words.
} bk_vim_walk;

/// What a step did.
typedef enum bk_vim_step {
    BK_VIM_STEP_NONE,   // There was nowhere to go.
    BK_VIM_STEP_LETTER, // It is on another letter of the line.
    BK_VIM_STEP_LINE,   // It is in another line.
    BK_VIM_STEP_END,    // It is at the end of the line.
} bk_vim_step;

bk_vim_walk bk_vim_walk_open(const bk_vim_window *window, bk_vim_place at, bool is_big);
void bk_vim_walk_to(bk_vim_walk *walk, bk_vim_place at);

/// `inc` and `dec`.
bk_vim_step bk_vim_walk_on(bk_vim_walk *walk);
bk_vim_step bk_vim_walk_back(bk_vim_walk *walk);

/// `incl` and `decl`: they do not stop at the end of a line that has something.
bk_vim_step bk_vim_walk_on_letter(bk_vim_walk *walk);
bk_vim_step bk_vim_walk_back_letter(bk_vim_walk *walk);

/// The letter where it is, or BK_VIM_NOWHERE at the end of a line.
uint32_t bk_vim_walk_letter(const bk_vim_walk *walk);
uint32_t bk_vim_walk_kind(const bk_vim_walk *walk);
bool bk_vim_walk_is_blank(const bk_vim_walk *walk);

// The motions. False if they could not go so far.

/// `w`. With `stops_at_end`, the last word ends with its line, as for an operator.
bool bk_vim_word_next(bk_vim_walk *walk, uint32_t count, bool stops_at_end);
/// `e`. With `stops`, it may stay in the word where it is, as `cw`.
bool bk_vim_word_end(bk_vim_walk *walk, uint32_t count, bool stops, bool stops_at_empty);
/// `b`.
bool bk_vim_word_before(bk_vim_walk *walk, uint32_t count, bool stops);
/// `ge`.
bool bk_vim_word_end_before(bk_vim_walk *walk, uint32_t count, bool stops_at_end);

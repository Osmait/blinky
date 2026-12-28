// The motions as commands: which key each one has, and where it goes.
#pragma once

#include "vim/structs.h"

#include <stdbool.h>
#include <stdint.h>

typedef enum bk_vim_reach {
    BK_VIM_EXCLUSIVE,
    BK_VIM_INCLUSIVE,
    BK_VIM_BY_LINES,
} bk_vim_reach;

/// The column that `j` wants after a motion.
typedef enum bk_vim_wants {
    BK_VIM_WANTS_PLACE,
    BK_VIM_WANTS_END,
    BK_VIM_WANTS_OLD,
    BK_VIM_WANTS_END_ONCE, // The end for the operator, and then the place: `g_`.
} bk_vim_wants;

/// Where a motion goes.
typedef struct bk_vim_target {
    bk_vim_place place;
    bk_vim_reach reach;
    bk_vim_wants wants;
    bool is_jump;
    bool is_exact; // The rule of the exclusive motions is not for it.
    bool is_big;   // What it deletes goes to `"1`.
    bool is_short; // There was not so much, so the keys that wait are not typed.
} bk_vim_target;

/// The ones that the same function finds are together: `bk_vim_motion_find` needs that order.
typedef enum bk_vim_motion {
    BK_VIM_MOTION_NONE,
    BK_VIM_MOTION_LEFT,
    BK_VIM_MOTION_ARROW_LEFT, // As `h`, with its own letter in `'whichwrap'`.
    BK_VIM_MOTION_BACKSPACE,
    BK_VIM_MOTION_RIGHT,
    BK_VIM_MOTION_ARROW_RIGHT,
    BK_VIM_MOTION_SPACE,
    BK_VIM_MOTION_UP,
    BK_VIM_MOTION_DOWN,
    BK_VIM_MOTION_WORD,
    BK_VIM_MOTION_BIG_WORD,
    BK_VIM_MOTION_WORD_END,
    BK_VIM_MOTION_BIG_WORD_END,
    BK_VIM_MOTION_WORD_BEFORE,
    BK_VIM_MOTION_BIG_WORD_BEFORE,
    BK_VIM_MOTION_END_BEFORE,
    BK_VIM_MOTION_BIG_END_BEFORE,
    BK_VIM_MOTION_LINE_START,
    BK_VIM_MOTION_FIRST_LETTER,
    BK_VIM_MOTION_LINE_END,
    BK_VIM_MOTION_LAST_LETTER,
    BK_VIM_MOTION_COLUMN,
    BK_VIM_MOTION_LINE_MIDDLE, // `gM`.
    BK_VIM_MOTION_FIND,
    BK_VIM_MOTION_FIND_AGAIN,
    BK_VIM_MOTION_FIND_BACK,
    BK_VIM_MOTION_TOP,
    BK_VIM_MOTION_BOTTOM,
    BK_VIM_MOTION_TEXT_END, // CTRL-End: the end of the line where `G` goes.
    BK_VIM_MOTION_BYTE,
    BK_VIM_MOTION_NEXT_LINE,
    BK_VIM_MOTION_LINE_BEFORE,
    BK_VIM_MOTION_THIS_LINE,
    BK_VIM_MOTION_PARAGRAPH,
    BK_VIM_MOTION_PARAGRAPH_BEFORE,
    BK_VIM_MOTION_SENTENCE,
    BK_VIM_MOTION_SENTENCE_BEFORE,
    BK_VIM_MOTION_MATCH,
    BK_VIM_MOTION_BRACKET, // `[(`, `[m`, `[*` and `[#`.
    BK_VIM_MOTION_SECTION,
    BK_VIM_MOTION_MARK,
    BK_VIM_MOTION_MARK_LINE,
    BK_VIM_MOTION_SEARCH,
    BK_VIM_MOTION_SEARCH_BACK,
    BK_VIM_MOTION_STAR,
    BK_VIM_MOTION_HASH,
    BK_VIM_MOTION_PART_STAR,
    BK_VIM_MOTION_PART_HASH,
    BK_VIM_MOTION_SCREEN_DOWN, // From here on, the ones that need the screen.
    BK_VIM_MOTION_SCREEN_UP,
    BK_VIM_MOTION_ROW_START,
    BK_VIM_MOTION_ROW_LETTER,
    BK_VIM_MOTION_ROW_END,
    BK_VIM_MOTION_ROW_MIDDLE,
    BK_VIM_MOTION_SCREEN_TOP,
    BK_VIM_MOTION_SCREEN_MIDDLE,
    BK_VIM_MOTION_SCREEN_BOTTOM,
} bk_vim_motion;

/// A motion with what it needs.
typedef struct bk_vim_move {
    bk_vim_motion motion;
    uint32_t letter;            // Of a mark, of `f`, or after `[`.
    const bk_vim_letter *whole; // Of `f`, or NULL if `letter` is all of it.
    uint32_t command;           // `f`, `t`, `F` or `T`.
    bool is_forward;
    bool is_closing;    // The sections that `}` ends, and `[M`.
    uint32_t count;     // As it was typed: zero is none.
    bk_vim_operator op; // The one that waits, if there is one.
} bk_vim_move;

/// The motion of a key without a prefix, and of one after `g`.
bk_vim_motion bk_vim_motion_of(uint32_t key);
bk_vim_motion bk_vim_motion_after_g(uint32_t key);

/// False if it cannot go there, and then the command fails.
bool bk_vim_motion_find(bk_vim_window *window, const bk_vim_move *move, bk_vim_target *target);

/// The cursor goes there.
void bk_vim_motion_go(bk_vim_window *window, const bk_vim_target *target);

/// The column that `j` wants after it.
void bk_vim_motion_want(bk_vim_window *window, const bk_vim_target *target);

/// `]'` and the others: a mark after the cursor, or before it.
bk_vim_target bk_vim_mark_next(
    const bk_vim_window *window, bool is_forward, bool is_exact, uint32_t count);

/// The column of a row for a wanted one: at the end, on the last letter or after it, as the mode
/// has it.
uint32_t bk_vim_row_column(const bk_vim_window *window, uint32_t row, uint32_t want);

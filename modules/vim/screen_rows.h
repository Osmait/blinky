// The window as Vim sees it: a first line, and how many rows of the screen each line takes. The
// rows are the ones of the view, so a line that is folded has none.
#pragma once

#include "vim/structs.h"

#include <stdbool.h>
#include <stdint.h>

typedef struct bk_vim_screen {
    const bk_vim_window *window;
    uint32_t rows; // Whole ones that fit in it.
    uint32_t columns;
    uint32_t top;   // Its first line.
    uint32_t first; // The first line of the text that is not hidden.
    uint32_t lines; // Of the text.
    uint32_t left;  // Pixels.
    bool is_moved;  // It does not start where a line does: the app moved it.
    bool wraps;     // If not, each line has one row.
} bk_vim_screen;

/// False if there is no view, or nobody knows yet how it is.
bool bk_vim_screen_get(const bk_vim_window *window, bk_vim_screen *screen);

/// Moves it so that `top` is the first line.
void bk_vim_screen_set(bk_vim_screen *screen, uint32_t top);

/// The line after another one that has rows, or `lines`. The one before it, or the first one that
/// is seen.
uint32_t bk_vim_screen_next(const bk_vim_screen *screen, uint32_t line);
uint32_t bk_vim_screen_before(const bk_vim_screen *screen, uint32_t line);

/// A row of the text, by its line. How many rows there are before it nobody knows until they are
/// measured, and measuring all of the text is not for a key.
typedef struct bk_vim_screen_spot {
    uint32_t line;
    uint32_t part; // Which one of the line.
} bk_vim_screen_spot;

/// Goes some rows. False if the text ends before, and then it is in its last row. From a line that
/// is folded, it goes from the row where the fold is.
bool bk_vim_screen_walk(
    const bk_vim_screen *screen, bk_vim_screen_spot *spot, uint32_t count, bool is_down);

/// The rows of a line, and the same but as many as fit at most.
uint32_t bk_vim_screen_rows_all(const bk_vim_screen *screen, uint32_t line);
uint32_t bk_vim_screen_rows(const bk_vim_screen *screen, uint32_t line);

/// The first line that is not seen whole, and how many rows are empty after the text.
typedef struct bk_vim_screen_end {
    uint32_t line;
    uint32_t empty;
} bk_vim_screen_end;

bk_vim_screen_end bk_vim_screen_bottom(const bk_vim_screen *screen);

/// Whether the row of the cursor is seen whole.
bool bk_vim_screen_sees(const bk_vim_screen *screen, uint32_t place);

/// Which row of its line a place is in.
uint32_t bk_vim_screen_part(const bk_vim_screen *screen, bk_vim_place place);

/// Whether a place is still in the row of its line that `bk_vim_screen_part` said. In a line of
/// more than 64 KiB the view counts the rows in parts, and until then the number is a guess: to
/// look for another row may count some, and all that was found with the old number is to be found
/// again. `turns` starts at zero, and after many of them the answer is that it is.
bool bk_vim_screen_still(
    const bk_vim_screen *screen, bk_vim_place place, uint32_t part, uint32_t *turns);

/// The letters of a line that start in one of its rows. A mark may be in the row after its letter.
typedef struct bk_vim_screen_letters {
    uint32_t start;
    uint32_t end;
    bool is_last;
} bk_vim_screen_letters;

bk_vim_screen_letters bk_vim_screen_letters_of(
    const bk_vim_screen *screen, uint32_t line, uint32_t part);

/// The byte of a row where a column is, counted from the start of the row.
uint32_t bk_vim_screen_column(
    const bk_vim_screen *screen, uint32_t line, uint32_t part, uint32_t column);

/// The same in the row where a place is.
uint32_t bk_vim_screen_column_by(const bk_vim_screen *screen, bk_vim_place place, uint32_t column);

typedef struct bk_vim_screen_rows_move {
    uint32_t count;
    bool is_down;
    bool is_each; // Each row is a step of the cursor, so one where it may not stay is not counted.
} bk_vim_screen_rows_move;

/// Moves the cursor some rows, with the column that was wanted. False if there are not so many, and
/// it is as far as it gets.
bool bk_vim_screen_go(bk_vim_window *window, bk_vim_screen_rows_move move);

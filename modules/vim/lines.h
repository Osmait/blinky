// The text of a window, line by line, and the columns of the screen.
//
// A line is valid until the next edit. One that does not fit in the room of the key is empty, and
// the room says that it is full.
#pragma once

#include "vim/structs.h"

#include <stdbool.h>
#include <stdint.h>

uint32_t bk_vim_rows(const bk_vim_window *window);
uint32_t bk_vim_row_last(const bk_vim_window *window);
uint32_t bk_vim_size(const bk_vim_window *window);

/// A line without its end.
bk_vim_text bk_vim_line(const bk_vim_window *window, uint32_t row);
uint32_t bk_vim_line_start(const bk_vim_window *window, uint32_t row);
uint32_t bk_vim_line_end(const bk_vim_window *window, uint32_t row);
uint32_t bk_vim_line_size(const bk_vim_window *window, uint32_t row);

/// Where the line after it starts, or the end of the text.
uint32_t bk_vim_line_next(const bk_vim_window *window, uint32_t row);

uint32_t bk_vim_byte_of(const bk_vim_window *window, bk_vim_place place);
bk_vim_place bk_vim_place_of(const bk_vim_window *window, uint32_t byte);

/// A copy of the text between two places.
bk_vim_text bk_vim_copy(const bk_vim_window *window, uint32_t start, uint32_t end);

bool bk_vim_place_is_before(bk_vim_place a, bk_vim_place b);
bool bk_vim_place_is(bk_vim_place a, bk_vim_place b);

/// The place on a letter, where a cursor of Normal can be, or also at the end of the line.
bk_vim_place bk_vim_on_letter(const bk_vim_window *window, bk_vim_place place);
bk_vim_place bk_vim_in_line(const bk_vim_window *window, bk_vim_place place);
uint32_t bk_vim_byte_on_letter(const bk_vim_window *window, bk_vim_place place);

/// The letter of a place, or BK_VIM_NOWHERE at the end of the line.
uint32_t bk_vim_letter_at(const bk_vim_window *window, bk_vim_place place);

uint32_t bk_vim_first_letter(const bk_vim_window *window, uint32_t row);

/// Where `^` goes: the first letter that is not blank, or the last blank.
uint32_t bk_vim_first_column(const bk_vim_window *window, uint32_t row);
uint32_t bk_vim_last_column(const bk_vim_window *window, uint32_t row);
uint32_t bk_vim_tab_size(const bk_vim_window *window);

/// The byte of a row that is on a column of the screen. `past_end` allows the end of the line.
uint32_t bk_vim_column_byte(
    const bk_vim_window *window, uint32_t row, uint32_t column, bool past_end);

// Of one line, as bytes.

uint32_t bk_vim_step_after(bk_vim_text line, uint32_t at);
uint32_t bk_vim_step_before(bk_vim_text line, uint32_t at);
uint32_t bk_vim_letter_in(bk_vim_text line, uint32_t at);
uint32_t bk_vim_blanks(bk_vim_text line);
bool bk_vim_is_blank_at(bk_vim_text line, uint32_t at);

/// How many columns the letter from `at` to `after` takes, if it starts at `column`.
uint32_t bk_vim_letter_columns(
    bk_vim_text line, uint32_t at, uint32_t after, uint32_t column, uint32_t tab_size);
uint32_t bk_vim_columns_before(bk_vim_text line, uint32_t at, uint32_t tab_size);
uint32_t bk_vim_columns_of(bk_vim_text line, uint32_t tab_size);
uint32_t bk_vim_byte_at_column(bk_vim_text line, uint32_t column, uint32_t tab_size, bool past_end);

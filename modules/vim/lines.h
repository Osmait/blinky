// The text of a window, line by line, and the columns of the screen.
//
// Who needs only what is around a place asks for it with the place, and it costs no room
// (`near.h`). `bk_vim_line` is for who needs all of a line. It is valid until the next edit, or
// until the document is asked for room. One that does not fit in the room of the key has no letters
// and `is_cut`, and the room says that it is full: the command ends there.
#pragma once

#include "vim/structs.h"

#include <stdbool.h>
#include <stdint.h>

uint32_t bk_vim_rows(const bk_vim_window *window);
uint32_t bk_vim_row_last(const bk_vim_window *window);

/// A document may have moved its letters. It does so with each edit, and also when it is only asked
/// for room or refuses an edit, and then its version is the same. The app may ask it between calls.
void bk_vim_letters_moved(struct blk_vim *vim);

/// The last row that Vim would count: the empty one after the last line break is not a line there.
uint32_t bk_vim_row_last_written(const bk_vim_window *window);
uint32_t bk_vim_size(const bk_vim_window *window);

/// A line without its end.
bk_vim_text bk_vim_line(const bk_vim_window *window, uint32_t row);

/// Copies the first bytes of a line, and says how many. They may end inside of a letter.
uint32_t bk_vim_line_top(
    const bk_vim_window *window, uint32_t row, uint8_t *bytes, uint32_t bytes_max);
uint32_t bk_vim_line_start(const bk_vim_window *window, uint32_t row);
uint32_t bk_vim_line_end(const bk_vim_window *window, uint32_t row);
uint32_t bk_vim_line_size(const bk_vim_window *window, uint32_t row);

/// Where the first line break is from a place on, or the end of the text. It looks for no line, so
/// it is for who goes through many in order.
uint32_t bk_vim_break_after(const bk_vim_window *window, uint32_t byte);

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

/// Where the letter after a place starts, or the end of the line, and the one before it.
uint32_t bk_vim_letter_after(const bk_vim_window *window, bk_vim_place place);
uint32_t bk_vim_letter_before(const bk_vim_window *window, bk_vim_place place);

/// The first and the last column of the screen that the letter of a place takes. At the end of the
/// line both are the one after the last letter.
void bk_vim_letter_edges(
    const bk_vim_window *window, bk_vim_place place, uint32_t *first, uint32_t *last);

/// The column of the screen where a cursor of Normal is seen: the last one of a tab, and the first
/// one of any other letter, however wide it is.
uint32_t bk_vim_cursor_column(const bk_vim_window *window, bk_vim_place place);

/// How many columns there are before a place, and in a whole row.
uint32_t bk_vim_columns_at(const bk_vim_window *window, bk_vim_place place);
uint32_t bk_vim_columns_in(const bk_vim_window *window, uint32_t row);
uint32_t bk_vim_indent_in(const bk_vim_window *window, uint32_t row);

/// The first bytes of a line, for a message, which has no room for more.
bk_vim_text bk_vim_line_head(const bk_vim_window *window, uint32_t row);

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

/// The same, from a place where a letter starts for sure. Who goes back over a line letter by
/// letter does not count all the flags of a row each time.
uint32_t bk_vim_step_back(bk_vim_text line, uint32_t at);
uint32_t bk_vim_letter_in(bk_vim_text line, uint32_t at);
uint32_t bk_vim_blanks(bk_vim_text line);
bool bk_vim_is_blank_at(bk_vim_text line, uint32_t at);

/// How many columns a text takes from the start of a line.
uint32_t bk_vim_text_columns(bk_vim_text text, uint32_t tab_size);

/// How many columns the letter from `at` to `after` takes, if it starts at `column`.
uint32_t bk_vim_letter_columns(
    bk_vim_text line, uint32_t at, uint32_t after, uint32_t column, uint32_t tab_size);

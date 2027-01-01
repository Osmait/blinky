// How one cursor moves over the text: by letters, by lines, to the ends of a line or of the text,
// and to blank lines. The same as `MoveOperations` of Monaco. It goes over the lines of the
// document or over the rows of a view, as Monaco does with its model and its view model (D7).
#pragma once

#include "base/units.h"
#include "edit/counted.h"
#include "edit/cursor.h"
#include "edit/rows.h"
#include "text/letters.h"
#include "text/reader.h"

#include <stdbool.h>
#include <stdint.h>

/// Larger than any line, as `Constants.MAX_SAFE_SMALL_INTEGER` of Monaco.
#define BK_MOVES_FAR 0x3FFFFFFF

/// Lines in a row, from `first` to before `end`, that are all blank or that all have text. The
/// cursors of a command that look for the next blank line go over the same ones.
typedef struct bk_moves_block {
    uint32_t first;
    uint32_t end; // As `first` for none.
} bk_moves_block;

typedef struct bk_moves_blocks {
    bk_moves_block of[2];    // With text, and blank.
    bk_moves_block stops[2]; // The only line of each where the last one that looked there stopped.
} bk_moves_blocks;

/// Lines that the rules of indentation pass over when they go up looking for the one that decides:
/// all from `stop` to before `from`. The cursors of a command go over the same ones.
typedef struct bk_moves_climb {
    uint32_t from;
    uint32_t stop; // As `from` for none.
} bk_moves_climb;

/// One for each thing that those rules look for, which `edit/indent.c` names.
#define BK_MOVES_CLIMBS 5U

typedef struct bk_moves_climbs {
    bk_moves_climb of[BK_MOVES_CLIMBS];
} bk_moves_climbs;

/// What a move reads. Valid as long as its reader.
typedef struct bk_moves {
    const bk_reader *reader;
    const bk_rows *rows; // If it is not NULL, a line is a row, and a column a byte of it.
    uint32_t tab_size;
    bool is_sticky_tab_stops;  // Spaces of indentation move as if they were tabs.
    bk_reader_seen *seen;      // Of this reader and of no other. NULL if nothing is remembered.
    bk_moves_blocks *blocks;   // The same, of the lines of the text. All zeros at the start.
    bk_counted_lines *counted; // The same, of the lines or of the rows.
    bk_moves_climbs *climbs;   // The same, of the lines of the text, for `edit/indent.h`.
} bk_moves;

uint32_t bk_moves_line_count(const bk_moves *moves);
/// Whether a line is one of them. A row always is: when a line is measured for the first time there
/// may be fewer rows than when somebody counted them. Past the last one, it reads the last one, and
/// the command runs again.
bool bk_moves_is_line(const bk_moves *moves, bk_line line);

/// The start of the letter that a spot is in, as a person sees letters, for one that was counted.
bk_spot bk_moves_whole_spot(const bk_moves *moves, bk_spot spot);

/// The letters of a line, from one of its bytes. Their place counts from `bk_moves_base`.
bk_letters bk_moves_letters(const bk_moves *moves, bk_spot spot);
uint32_t bk_moves_base(const bk_moves *moves, bk_line line);

/// The visible columns before a row that is not in the text. Zero for a line.
uint32_t bk_moves_blanks(const bk_moves *moves, bk_line line);

/// The visible column of a spot, and the byte of a line that is closest to one.
uint32_t bk_moves_visible(const bk_moves *moves, bk_spot spot);
uint32_t bk_moves_find(const bk_moves *moves, bk_line line, uint32_t visible);

/// Bytes of a line, without its break.
uint32_t bk_moves_line_bytes(const bk_moves *moves, bk_line line);

/// The byte of the first letter that is not a space or a tab, or `UINT32_MAX` for a blank line.
uint32_t bk_moves_first_text(const bk_moves *moves, bk_line line);

/// The byte after the last letter that is not a space or a tab, or `UINT32_MAX` for a blank line.
uint32_t bk_moves_last_text(const bk_moves *moves, bk_line line);

/// Units of UTF-16 before a byte of a line, as Monaco counts columns.
uint32_t bk_moves_units(const bk_moves *moves, bk_spot spot);

/// The byte of a line with so many units of UTF-16 before it. Past the end, the end; inside a
/// letter, its start.
uint32_t bk_moves_column_of_units(const bk_moves *moves, bk_line line, uint32_t units);

/// The spot one grapheme to the left, or the end of the line before.
bk_spot bk_moves_left_spot(const bk_moves *moves, bk_spot spot);

/// The spot one grapheme to the right, or the start of the next line.
bk_spot bk_moves_right_spot(const bk_moves *moves, bk_spot spot);

/// To the left. A selection goes to its start, unless it is selecting. `units` more than one jumps
/// `units - 1` units of UTF-16 first, as Monaco does, and zero jumps one to the other side.
bk_cursor bk_moves_left(
    const bk_moves *moves, const bk_cursor *cursor, bool is_selecting, uint32_t units);
bk_cursor bk_moves_right(
    const bk_moves *moves, const bk_cursor *cursor, bool is_selecting, uint32_t units);

/// Up or down by lines, keeping the visible column.
bk_cursor bk_moves_up(
    const bk_moves *moves, const bk_cursor *cursor, bool is_selecting, uint32_t lines);
bk_cursor bk_moves_down(
    const bk_moves *moves, const bk_cursor *cursor, bool is_selecting, uint32_t lines);

/// Both ends of the selection one line up or down, for a new cursor above or below.
bk_cursor bk_moves_translate_up(const bk_moves *moves, const bk_cursor *cursor);
bk_cursor bk_moves_translate_down(const bk_moves *moves, const bk_cursor *cursor);

/// Where a spot goes when it changes to another line, keeping its visible column. `line` may be
/// outside of the text, before the first line or after the last.
typedef struct bk_moves_vertical {
    bk_spot spot;
    int32_t leftover;
} bk_moves_vertical;

bk_moves_vertical bk_moves_to_line(
    const bk_moves *moves, bk_spot spot, int32_t leftover, int64_t line, bool is_edge_allowed);

/// To the start of the blank line before, or after.
bk_cursor bk_moves_blank_before(const bk_moves *moves, const bk_cursor *cursor, bool is_selecting);
bk_cursor bk_moves_blank_after(const bk_moves *moves, const bk_cursor *cursor, bool is_selecting);

/// To the first letter of the line, or to its start if it is already there.
bk_cursor bk_moves_home(const bk_moves *moves, const bk_cursor *cursor, bool is_selecting);

/// To the end of the line. A sticky one stays at the end of the lines it goes up or down to.
bk_cursor bk_moves_end(
    const bk_moves *moves, const bk_cursor *cursor, bool is_selecting, bool is_sticky);

/// To the start or the end of the text.
bk_cursor bk_moves_top(const bk_moves *moves, const bk_cursor *cursor, bool is_selecting);
bk_cursor bk_moves_bottom(const bk_moves *moves, const bk_cursor *cursor, bool is_selecting);

/// A cursor of the text as one of the rows, and back. Without rows, the same one.
bk_cursor bk_moves_to_rows(const bk_moves *moves, const bk_cursor *cursor);
bk_cursor bk_moves_to_text(const bk_moves *moves, const bk_cursor *cursor);

/// What the first column of a row has left when a hint is there. For Monaco that column is before
/// the blanks of the row, and not after them. When it finds no text in a row, it is even one
/// before.
int32_t bk_moves_first_leftover(const bk_moves *moves, bk_line line, uint32_t before);

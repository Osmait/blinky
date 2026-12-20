// How one cursor moves over the text: by letters, by lines, to the ends of a line or of the text,
// and to blank lines. The same as `MoveOperations` of Monaco. The projection of 2b is the same as
// the text, so the lines of the view are the lines of the document (D7).
#pragma once

#include "base/units.h"
#include "edit/cursor.h"
#include "text/reader.h"

#include <stdbool.h>
#include <stdint.h>

/// Larger than any line, as `Constants.MAX_SAFE_SMALL_INTEGER` of Monaco.
#define BK_MOVES_FAR 0x3FFFFFFF

/// What a move reads. Valid as long as its reader.
typedef struct bk_moves {
    const bk_reader *reader;
    uint32_t tab_size;
    bool is_sticky_tab_stops; // Spaces of indentation move as if they were tabs.
} bk_moves;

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

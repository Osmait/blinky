// How far some lines were counted. The cursors of a command are often in one long line, from left
// to right, so each count goes on where the one before ended, and not from the start of the line.
#pragma once

#include "base/units.h"
#include "edit/columns.h"

#include <stdbool.h>
#include <stdint.h>

/// A shorter line is counted from its start, and takes the place of no other one here.
#define BK_COUNTED_BYTES_MIN 256U

/// What is counted. Each one goes on only with its own.
typedef enum bk_counted_kind {
    BK_COUNTED_VISIBLE,     // The visible column of a byte.
    BK_COUNTED_VISIBLE_END, // The one of the end of a line.
    BK_COUNTED_FIND,        // The byte of a visible column.
    BK_COUNTED_UNITS,       // The units of UTF-16, which are in the place of the visible columns.
    BK_COUNTED_UNITS_FIND,  // The byte of a unit of UTF-16.
    BK_COUNTED_UNITS_END,   // The units of a whole line.
    BK_COUNTED_KINDS,
} bk_counted_kind;

typedef struct bk_counted_line {
    uint32_t line;
    bk_columns_walk at; // At zero bytes for none.
} bk_counted_line;

/// Where the text of a line is. Each one is remembered apart.
typedef enum bk_counted_text_kind {
    BK_COUNTED_FIRST_TEXT,  // The first byte that is not a blank.
    BK_COUNTED_LAST_TEXT,   // The one after the last that is not a blank.
    BK_COUNTED_INDENTATION, // Of the line of a row, whose number it has: the bytes of its blanks.
    BK_COUNTED_TEXT_KINDS,
} bk_counted_text_kind;

typedef struct bk_counted_text {
    uint32_t line;
    uint32_t column; // Or UINT32_MAX for a line without text.
    bool is_set;
} bk_counted_text;

/// Bytes of a line that are all spaces, from where the first one of them is.
typedef struct bk_counted_spaces {
    uint32_t line;
    uint32_t from;
    uint32_t to; // As `from` for none.
} bk_counted_spaces;

/// Two lines of each kind: the one where the cursors are, and the one where they go. All zeros at
/// the start, and again when a line has another text or another number.
typedef struct bk_counted_lines {
    bk_counted_line of[BK_COUNTED_KINDS][2];
    uint8_t last[BK_COUNTED_KINDS]; // The one of the two that was written last.
    bk_counted_text texts[BK_COUNTED_TEXT_KINDS][2];
    uint8_t texts_last[BK_COUNTED_TEXT_KINDS];
    bk_counted_spaces spaces;
} bk_counted_lines;

/// Where to go on in a line, with at most so many bytes and columns, or `start`. `lines` may be
/// NULL.
bk_columns_walk bk_counted_get(const bk_counted_lines *lines, bk_counted_kind kind, bk_line line,
    uint32_t bytes_max, uint32_t visible_max, bk_columns_walk start);

/// Remembers how far a line was counted. Nothing happens without `lines`.
void bk_counted_put(
    bk_counted_lines *lines, bk_counted_kind kind, bk_line line, bk_columns_walk at);

/// Where the text of a line is, if it was remembered. `lines` may be NULL.
bool bk_counted_text_get(
    const bk_counted_lines *lines, bk_counted_text_kind kind, bk_line line, uint32_t *column);

/// Remembers it, if finding it took reading enough bytes. Nothing happens without `lines`.
void bk_counted_text_put(bk_counted_lines *lines, bk_counted_text_kind kind, bk_line line,
    uint32_t column, uint32_t bytes_read);

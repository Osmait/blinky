// The rows of one line: from a place of its text to a place of a row and back, with the text of the
// hints in the middle. The same as `ModelLineProjectionData` of Monaco.
//
// It owns nothing: the hints and the cuts belong to whoever calls, and do not change meanwhile. The
// blanks that a row after the first one starts with are not places of it here, as they are in
// Monaco: the cursor is never there.
#pragma once

#include "view/wrapping.h"

#include <stdbool.h>
#include <stdint.h>

#define BK_LINE_ROWS_NO_HINT UINT32_MAX

/// On which side of a hint the cursor may stop: `InjectedTextCursorStops`.
typedef enum bk_hint_stops {
    BK_HINT_STOPS_BOTH,
    BK_HINT_STOPS_RIGHT,
    BK_HINT_STOPS_LEFT,
    BK_HINT_STOPS_NONE,
} bk_hint_stops;

/// The text that somebody adds to a line without writing it: an inlay hint, a ghost text.
typedef struct bk_row_hint {
    uint32_t at;     // The byte of the line where it is.
    uint32_t before; // The bytes of the hints of the line before it.
    uint32_t bytes;
    bk_hint_stops stops;
    uint32_t index; // In the hints of the view, for who wants its text.
} bk_row_hint;

/// To which side a place goes when it may be in two: at a cut or at a hint. `PositionAffinity`.
typedef enum bk_affinity {
    BK_AFFINITY_NONE,
    BK_AFFINITY_LEFT,
    BK_AFFINITY_RIGHT,
    BK_AFFINITY_LEFT_OF_HINT, // Only at a hint.
    BK_AFFINITY_RIGHT_OF_HINT,
} bk_affinity;

typedef struct bk_line_rows {
    const bk_row_hint *hints;    // In order.
    const bk_wrapping_cut *cuts; // The end of each row in the line with its hints. At least one.
    uint32_t hints_count;
    uint32_t rows_count;
} bk_line_rows;

typedef struct bk_row_place {
    uint32_t row; // Of the line, from zero.
    uint32_t at;  // A byte of the row with its hints.
} bk_row_place;

/// How many bytes a row has, with its hints.
uint32_t bk_line_rows_bytes(const bk_line_rows *rows, uint32_t row);

/// Where a byte of the line is. At a hint, it is before it, unless the affinity is to the right.
bk_row_place bk_line_rows_place(const bk_line_rows *rows, uint32_t at, bk_affinity affinity);

/// The byte of the line of a place. Inside of a hint, the one where it is.
uint32_t bk_line_rows_text_at(const bk_line_rows *rows, bk_row_place place);

/// The place where the cursor stops if it wants to be at this one.
bk_row_place bk_line_rows_stop(const bk_line_rows *rows, bk_row_place place, bk_affinity affinity);

/// The hint at a place, also at its ends, or `BK_LINE_ROWS_NO_HINT`.
uint32_t bk_line_rows_hint(const bk_line_rows *rows, bk_row_place place);

/// The same without rows, for whoever finds them in another way: `joined` is a byte of the line
/// with its hints, and only the hints of `rows` are read.
uint32_t bk_line_rows_join(const bk_line_rows *rows, uint32_t at, bk_affinity affinity);
uint32_t bk_line_rows_split(const bk_line_rows *rows, uint32_t joined);
uint32_t bk_line_rows_hint_at(const bk_line_rows *rows, uint32_t joined);
uint32_t bk_line_rows_leave(const bk_line_rows *rows, uint32_t joined, bk_affinity affinity);

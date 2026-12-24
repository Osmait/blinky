// The places of the rows of a line, as `ModelLineProjectionData` of Monaco gives them. The view
// finds the row in its own way, and the rest is `view/line_rows.h`.
#pragma once

#include "edit/rows.h"
#include "view/line_rows.h"

#include <stdint.h>

/// How many bytes a row has, with its hints.
uint32_t row_places_bytes(const bk_line_rows *rows, uint32_t row);

/// Where a byte of the line is. At a hint, it is before it, unless the affinity is to the right.
bk_row_place row_places_place(const bk_line_rows *rows, uint32_t at, bk_affinity affinity);

/// The byte of the line of a place. Inside of a hint, the one where it is.
uint32_t row_places_text_at(const bk_line_rows *rows, bk_row_place place);

/// The place where the cursor stops if it wants to be at this one.
bk_row_place row_places_stop(const bk_line_rows *rows, bk_row_place place, bk_affinity affinity);

/// The hint at a place, also at its ends, or `BK_LINE_ROWS_NO_HINT`.
uint32_t row_places_hint(const bk_line_rows *rows, bk_row_place place);

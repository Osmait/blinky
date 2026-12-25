// The guides of the rows of a view: the ones of the indentation and the ones of the pairs of
// brackets, together. `getGuidesByLine` of the overlay of Monaco, with what `viewModelLines.ts`
// does when a line is wrapped.
#pragma once

#include "blinky.h"
#include "edit/cursor.h"
#include "language/bracket_find.h"
#include "language/bracket_guides.h"
#include "language/bracket_pairs.h"
#include "language/indents.h"
#include "view/projection.h"
#include "view/row_order.h"

#include <stdbool.h>
#include <stdint.h>

typedef blk_guide bk_row_guide;

typedef struct bk_row_guides_source {
    bk_projection *projection;
    bk_indents *indents;     // NULL without the guides of the indentation.
    bk_bracket_pairs *pairs; // NULL without the ones of the brackets.
    uint32_t indent_size;
    uint32_t row_first;
    uint32_t rows_count;
    uint32_t cursor;       // A place of the text that is seen.
    uint32_t cursor_line;  // Its line.
    uint32_t units_narrow; // Of a column.
    uint64_t width_max;    // One that is further to the right is not painted.
    bk_bracket_across across;
    bool has_inactive; // Also the pairs that are not around the cursor.
    bool highlights_pair;
    bool highlights_indent;
    bool highlights_both; // The one of the indentation also where there are ones of brackets.
    bool by_kind;
    bk_row_order *order; // Of the rows in two directions, already started. Or NULL.
} bk_row_guides_source;

/// Room for the work. Each one says how many it has.
typedef struct bk_row_guides_room {
    bk_bracket_found_pairs pairs;
    bk_bracket_found_guides brackets;
    uint16_t *levels; // One for each line.
    uint32_t levels_max;
    uint8_t *text; // The letters of one row.
    uint32_t text_bytes_max;
} bk_row_guides_room;

typedef struct bk_row_guides {
    bk_row_guide *guides;
    uint32_t max;
    uint32_t count;
    bool has_more; // Some did not fit.
    bool is_guess; // Some lines were not read or measured yet, and there may be others.
    bool is_rough; // The width of some letter is missing.
} bk_row_guides;

/// The guides of some rows, by row and from the start of its line. Fills `guides->count` and what
/// is after it. The rows of a frame are the ones that it painted. Others may be of lines that
/// nobody measured, which are measured, and then these are the ones that there are after that.
void bk_row_guides_find(
    const bk_row_guides_source *source, bk_row_guides_room *room, bk_row_guides *guides);

// Where the letters of an edit are in a view, in pixels from the start of everything. The ones of
// the document are asked to its projection, and the new ones are only measured.
#pragma once

#include "base/units.h"
#include "edit/rows.h"
#include "rules/names.h"
#include "view/projection.h"

#include <stdbool.h>
#include <stdint.h>

/// How many lines, and rows of each one, are measured to know which is the widest.
#define BK_EDIT_MEASURE_LINES_MAX 256U
#define BK_EDIT_MEASURE_ROWS_MAX 64U

typedef struct bk_edit_measure {
    bk_projection *projection;
    uint8_t *row_text; // Of `row_bytes_max`, for the letters of one row.
    uint32_t row_bytes_max;
    uint32_t units; // Of a width, in each pixel.
    uint32_t space_top;
    bool is_rough; // Some width is missing.
} bk_edit_measure;

typedef struct bk_edit_spot {
    uint64_t top; // Of its row.
    uint32_t left;
    uint32_t height;
    uint32_t row;
} bk_edit_spot;

/// A place of the text. In a hidden line, as `bk_projection_place_of`.
bk_edit_spot bk_edit_measure_spot(bk_edit_measure *self, bk_byte place, bk_affinity affinity);

/// Part of a row: from a place on, or from the start of the row, up to another place or the end.
typedef struct bk_edit_stretch {
    uint64_t top;
    uint32_t left;
    uint32_t right;
    uint32_t height;
} bk_edit_stretch;

/// What a row has of a range of the text. The row is one of the ones that the range touches.
bk_edit_stretch bk_edit_measure_stretch(
    bk_edit_measure *self, uint32_t row, bk_byte start, bk_byte end);

/// The rows of a line that is seen, from the top of the first one to the end of the last one.
typedef struct bk_edit_rows {
    uint64_t top;
    uint64_t bottom;
    uint32_t first;  // A row.
    uint32_t height; // Of the first one.
} bk_edit_rows;

bk_edit_rows bk_edit_measure_line(bk_edit_measure *self, uint32_t line);

/// The widest row of some lines, up to before `end`. A hidden line has no width.
uint32_t bk_edit_measure_widest(bk_edit_measure *self, uint32_t first, uint32_t end);

/// How wide a text is that is not in the document, in units, after `before` of them in its line.
uint64_t bk_edit_measure_text(bk_edit_measure *self, bk_name text, uint64_t before);

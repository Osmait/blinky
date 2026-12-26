// Where the letters of an edit are in a view, in pixels from the start of everything. The ones of
// the document are asked to its projection, and the new ones are only measured.
//
// An edit in a line from right to left has the same geometry as any other, but seen from the right
// side. So with an `axis` every pixel is counted from it to the left, and who makes the boxes turns
// all of them around at the end.
#pragma once

#include "base/units.h"
#include "edit/rows.h"
#include "rules/names.h"
#include "view/projection.h"
#include "view/row_order.h"

#include <stdbool.h>
#include <stdint.h>

/// How many lines that are seen, and rows of each one, are measured to know which is the widest.
#define BK_EDIT_MEASURE_LINES_MAX 256U
#define BK_EDIT_MEASURE_ROWS_MAX 64U

typedef struct bk_edit_measure {
    bk_projection *projection;
    uint8_t *row_text; // Of `row_bytes_max`, for the letters of one row.
    uint32_t row_bytes_max;
    uint32_t units; // Of a width, in each pixel.
    uint32_t space_top;
    bool is_rough;       // Some width is missing.
    bk_row_order *order; // Of the rows in two directions, started. Or NULL.
    uint32_t axis;       // The right side, if the pixels go from it to the left. Or zero.
} bk_edit_measure;

typedef struct bk_edit_spot {
    uint64_t top; // Of its row.
    uint32_t left;
    uint32_t height;
    uint32_t row;
} bk_edit_spot;

/// A place of the text. In a hidden line, as `bk_projection_place_of`.
bk_edit_spot bk_edit_measure_spot(bk_edit_measure *self, bk_byte place, bk_affinity affinity);

/// Letters that go in a row, in the room that a hint with only their width has, or would have.
typedef struct bk_edit_gap {
    uint32_t left;  // From the left, whatever the axis is.
    uint32_t width; // Less than the one asked for if the rest is at the left of everything.
    bool is_from_right;
} bk_edit_gap;

bk_edit_gap bk_edit_measure_gap(bk_edit_measure *self, bk_byte place, uint32_t width);

/// Where a line starts after its first blanks.
uint32_t bk_edit_measure_indent(bk_edit_measure *self, uint32_t line, uint32_t blanks);

/// Whether a line that is seen goes from right to left.
bool bk_edit_measure_is_from_right(bk_edit_measure *self, uint32_t line);

/// Part of a row: from a place on, or from the start of the row, up to another place or the end.
typedef struct bk_edit_stretch {
    uint64_t top;
    uint32_t left;
    uint32_t right;
    uint32_t height;
} bk_edit_stretch;

/// What a row has of a range of the text, from its first letter on the screen to the last one. The
/// row is one of the ones that the range touches.
bk_edit_stretch bk_edit_measure_stretch(
    bk_edit_measure *self, uint32_t row, bk_byte start, bk_byte end);

/// The same, by parts: the letters of a row in two directions may not be together.
typedef struct bk_edit_parts {
    bk_edit_stretch all;
    bk_row_order_boxes boxes;
    bool is_ordered;
    bool is_over;
} bk_edit_parts;

/// Nothing else is measured until its end.
bk_edit_parts bk_edit_measure_parts(
    bk_edit_measure *self, uint32_t row, bk_byte start, bk_byte end);
bool bk_edit_measure_next(const bk_edit_measure *self, bk_edit_parts *parts, bk_edit_stretch *part);

/// All the letters of a row, and the byte of its line where it starts.
bk_edit_stretch bk_edit_measure_row(bk_edit_measure *self, uint32_t row, uint32_t *start);

/// The rows of a line that is seen, from the top of the first one to the end of the last one.
typedef struct bk_edit_rows {
    uint64_t top;
    uint64_t bottom;
    uint32_t first;  // A row.
    uint32_t height; // Of the first one.
} bk_edit_rows;

bk_edit_rows bk_edit_measure_line(bk_edit_measure *self, uint32_t line);

/// Where the letters of some lines end, up to before `end`: the widest row. A hidden line has none.
uint32_t bk_edit_measure_widest(bk_edit_measure *self, uint32_t first, uint32_t end);

/// How wide a text is that is not in the document, in units, after `before` of them in its line.
uint64_t bk_edit_measure_text(bk_edit_measure *self, bk_name text, uint64_t before);

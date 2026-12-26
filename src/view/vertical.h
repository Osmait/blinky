// The height of everything in a view: rows, zones and the space before and after them. In pixels
// from the top, as the `LinesLayout` of Monaco. While there are lines that nobody measured, what is
// after them is a guess.
#pragma once

#include "base/result.h"
#include "base/units.h"
#include "edit/rows.h"
#include "text/marks.h"
#include "view/heights.h"
#include "view/projection.h"

#include <stdint.h>

#define BK_NO_ZONE UINT32_MAX

/// Something with a height.
typedef struct bk_box {
    uint64_t top;
    uint32_t height;
} bk_box;

/// What is at a height. In a zone, the row is the one after it.
typedef struct bk_vertical_spot {
    uint32_t row;
    uint32_t zone; // Its index, or `BK_NO_ZONE`.
    bk_box box;    // Of the zone, or else of the row.
} bk_vertical_spot;

/// Of a normal row. Everything that is in rows changes with it.
void bk_vertical_row_height_set(bk_projection *projection, uint32_t row_height);

/// The same as `bk_heights_zone_add` and `bk_heights_tall_add`. The place is one of the text.
bk_result bk_vertical_zone_add(
    bk_projection *projection, const bk_zone_options *options, bk_mark *added);
void bk_vertical_zone_remove(bk_projection *projection, bk_mark zone);
/// Another height. `BK_INVALID` if it is too high.
bk_result bk_vertical_zone_change(bk_projection *projection, bk_mark zone, uint32_t height);
bk_result bk_vertical_tall_add(
    bk_projection *projection, bk_mark_range range, uint32_t parts, bk_mark *added);
void bk_vertical_tall_remove(bk_projection *projection, bk_mark tall);

/// Of all the rows and zones.
uint64_t bk_vertical_height(const bk_projection *projection);

/// Where a row is. It measures its line.
bk_box bk_vertical_row(bk_projection *projection, uint32_t row);

/// The same for who goes row by row. `span` remembers where the last one was, and starts with
/// zeros.
bk_box bk_vertical_row_near(bk_projection *projection, uint32_t row, bk_span *span);
/// A place of the text. With an `aside`, as `bk_projection_place_aside`, and the affinity is none.
typedef struct bk_vertical_asked {
    bk_byte place;
    bk_affinity affinity;
    uint32_t aside;
} bk_vertical_asked;

/// The row of a place of the text and where that row is, which agree. Who asks for them one after
/// the other may have the number of a row that is another one by then.
bk_view_place bk_vertical_place(
    bk_projection *projection, const bk_vertical_asked *asked, bk_box *box);
/// What is at a height. Past the end, the last row.
bk_vertical_spot bk_vertical_at(bk_projection *projection, uint64_t height);
/// The same for who goes down. `span` is as in `bk_vertical_row_near`, and what is measured after
/// it does not move it.
bk_vertical_spot bk_vertical_at_near(bk_projection *projection, uint64_t height, bk_span *span);

/// Where a line that is seen is, without reading it: all its rows. It is exact if every line around
/// it was measured and has one row. If nobody measured it, it is where it would be by how many
/// lines there are before it. False for the others, and then `bk_vertical_row` knows better.
bool bk_vertical_line_box(const bk_projection *projection, bk_line line, bk_box *box);
/// The line at a height, without measuring it, and in a zone perhaps the one after it. All the ones
/// before it end there or before, if every line around it has one row. If not, it is a guess, as if
/// all of them had the same rows, and `bk_vertical_at` knows better. Past the end, the last one
/// that is seen.
bk_line bk_vertical_line_at(const bk_projection *projection, uint64_t height);

/// For the projection: some lines changed, and what they have over their rows is looked at again.
void bk_vertical_refresh(bk_projection *projection, bk_line line, uint32_t lines);
void bk_vertical_line_measure(bk_projection *projection, bk_line line);

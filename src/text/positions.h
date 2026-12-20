// Lines and columns. A place is the same for everybody, but a column is counted in different units:
// Monaco and the LSP use UTF-16, and a server of the LSP may ask for UTF-8 or UTF-32.
#pragma once

#include "base/tree_nodes.h"
#include "base/units.h"
#include "text/reader.h"

#include <stdint.h>

typedef enum bk_encoding {
    BK_ENCODING_UTF8,
    BK_ENCODING_UTF16,
    BK_ENCODING_UTF32,
} bk_encoding;

typedef struct bk_position {
    bk_line line;
    uint32_t column; // From zero. Its units depend on an `bk_encoding`.
} bk_position;

typedef struct bk_range {
    bk_position start;
    bk_position end;
} bk_range;

typedef struct bk_places {
    bk_tree_sums start;
    bk_tree_sums end;
} bk_places;

/// An empty text has one line.
uint32_t bk_line_count(const bk_reader *reader);

/// Where a line starts, and where it ends without its line break. The line has to exist.
bk_tree_sums bk_line_start(const bk_reader *reader, bk_line line);
bk_tree_sums bk_line_end(const bk_reader *reader, bk_line line);

/// The place of a position that comes from outside. If there is none, the closest one before it:
/// the end of a line for a column that is too long, the end of the text for a line that does not
/// exist, and the start of a letter for a column inside of it.
bk_tree_sums bk_position_find(const bk_reader *reader, bk_position position, bk_encoding encoding);

/// The places of a range that comes from outside, in any order. The letters that it cuts are
/// inside, so it never leaves half of one. If it has nothing, it stays without anything.
bk_places bk_range_find(const bk_reader *reader, const bk_range *range, bk_encoding encoding);

/// The position of a place.
bk_position bk_position_of(
    const bk_reader *reader, const bk_tree_sums *place, bk_encoding encoding);

/// The place with so many units of UTF-16 before it, or the closest one before.
bk_tree_sums bk_unit_find(const bk_reader *reader, bk_unit unit);

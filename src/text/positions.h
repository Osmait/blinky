// Lines and columns. A place is the same for everybody, but a column is counted in different units:
// Monaco and the LSP use UTF-16, and a server of the LSP may ask for UTF-8 or UTF-32.
#pragma once

#include "base/tree_nodes.h"
#include "base/units.h"
#include "text/reader.h"

#include <stdint.h>

typedef enum blk_encoding {
    BLK_ENCODING_UTF8,
    BLK_ENCODING_UTF16,
    BLK_ENCODING_UTF32,
} blk_encoding;

typedef struct blk_position {
    blk_line line;
    uint32_t column; // From zero. Its units depend on an `blk_encoding`.
} blk_position;

typedef struct blk_range {
    blk_position start;
    blk_position end;
} blk_range;

typedef struct blk_places {
    blk_tree_sums start;
    blk_tree_sums end;
} blk_places;

/// An empty text has one line.
uint32_t blk_line_count(const blk_reader *reader);

/// Where a line starts, and where it ends without its line break. The line has to exist.
blk_tree_sums blk_line_start(const blk_reader *reader, blk_line line);
blk_tree_sums blk_line_end(const blk_reader *reader, blk_line line);

/// The place of a position that comes from outside. If there is none, the closest one before it:
/// the end of a line for a column that is too long, the end of the text for a line that does not
/// exist, and the start of a letter for a column inside of it.
blk_tree_sums blk_position_find(
    const blk_reader *reader, blk_position position, blk_encoding encoding);

/// The places of a range that comes from outside, in any order. The letters that it cuts are
/// inside, so it never leaves half of one. If it has nothing, it stays without anything.
blk_places blk_range_find(const blk_reader *reader, const blk_range *range, blk_encoding encoding);

/// The position of a place.
blk_position blk_position_of(
    const blk_reader *reader, const blk_tree_sums *place, blk_encoding encoding);

/// The place with so many units of UTF-16 before it, or the closest one before.
blk_tree_sums blk_unit_find(const blk_reader *reader, blk_unit unit);

// Lines and columns. A place is the same for everybody, but a column is counted in different units:
// Monaco and the LSP use UTF-16, and a server of the LSP may ask for UTF-8 or UTF-32.
#pragma once

#include "base/tree_nodes.h"
#include "base/units.h"
#include "text/reader.h"

#include <stdint.h>

typedef enum ed_encoding {
    ED_ENCODING_UTF8,
    ED_ENCODING_UTF16,
    ED_ENCODING_UTF32,
} ed_encoding;

typedef struct ed_position {
    ed_line line;
    uint32_t column; // From zero. Its units depend on an `ed_encoding`.
} ed_position;

/// An empty text has one line.
uint32_t ed_line_count(const ed_reader *reader);

/// Where a line starts, and where it ends without its line break. The line has to exist.
ed_tree_sums ed_line_start(const ed_reader *reader, ed_line line);
ed_tree_sums ed_line_end(const ed_reader *reader, ed_line line);

/// The place of a position that comes from outside. If there is none, the closest one before it:
/// the end of a line for a column that is too long, the end of the text for a line that does not
/// exist, and the start of a letter for a column inside of it.
ed_tree_sums ed_position_find(const ed_reader *reader, ed_position position, ed_encoding encoding);

/// The position of a place.
ed_position ed_position_of(
    const ed_reader *reader, const ed_tree_sums *place, ed_encoding encoding);

/// The place with so many units of UTF-16 before it, or the closest one before.
ed_tree_sums ed_unit_find(const ed_reader *reader, ed_unit unit);

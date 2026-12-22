// The text that a screen reader has: the page of rows where the selection is, as
// `SimplePagedScreenReaderStrategy` of Monaco gives it. It only says which parts of the text they
// are, so nothing is copied, and a page may be of any size.
#pragma once

#include "base/units.h"
#include "text/marks.h"
#include "view/projection.h"

#include <stdbool.h>
#include <stdint.h>

/// The page goes from `text.start` to `text.end`, without what `skipped` has: the pages in the
/// middle of a long selection. The selection is inside, and so is what is skipped inside of it.
typedef struct bk_reader_page {
    bk_mark_range text;
    bk_mark_range skipped; // Empty if there is nothing.
    uint32_t rows_before;  // In the page, before the row where the selection starts.
    /// The selection ends in an empty last line. A reader needs one more line break after the text
    /// to be there.
    bool is_last_line_empty;
} bk_reader_page;

/// Pages have `page_rows` rows, at least one, from the first row of the text. Lines that nobody
/// measured are a guess, as in `bk_projection_rows`: when their rows are known, the pages after
/// them may start at another place.
bk_reader_page bk_reader_page_of(
    bk_projection *projection, bk_mark_range selection, uint32_t page_rows);

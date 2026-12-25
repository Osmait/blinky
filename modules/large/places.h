// A place of the document and a byte of the file are not the same number: the window starts
// somewhere, inside there is no `\r`, and a byte that is no letter takes three there.
#pragma once

#include "large/structs.h"

#include <stdint.h>

/// A page whose text is in a document: the one of the window, or the one of a search.
typedef struct bk_large_placed {
    const blk_text *text; // Of the document.
    uint32_t index;       // In the table of pages.
    uint32_t start;       // In the document.
    uint32_t text_bytes;
} bk_large_placed;

/// One of the window.
bk_large_placed bk_large_placed_of(const blk_large *large, uint32_t slot);

/// The bytes before a place of a page, `text_at` being of its text. **Reads** only if its lines end
/// in several ways or it has something that is not UTF-8, and never for its end.
blk_result bk_large_place_raw(
    blk_large *large, const bk_large_placed *page, uint32_t text_at, uint32_t *raw_at);

/// The other way round. It goes back to the start of a letter, or of a line break.
blk_result bk_large_place_text(
    blk_large *large, const bk_large_placed *page, uint32_t raw_at, uint32_t *text_at);

/// The start of the letter that has a place of a document, with all that is known of it.
blk_place bk_large_place_letter(const blk_text *text, uint32_t place);

/// The line of a place of a document, which may be inside of a letter.
uint32_t bk_large_place_line(const blk_text *text, uint32_t place);

/// Where a place of the window is in the file, being the end of something in an edited page. If it
/// is between two pages it is the end of the first one, so nothing is read.
uint64_t bk_large_place_end_byte(blk_large *large, uint32_t place);

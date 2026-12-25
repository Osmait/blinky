// A place of the document and a byte of the file are not the same number: the window starts
// somewhere, inside there is no `\r`, and a byte that is no letter takes three there.
#pragma once

#include "large/structs.h"

#include <stdint.h>

/// The bytes before a place of a page that is shown, `text_at` being of its text. **Reads** only if
/// its lines end in several ways or it has something that is not UTF-8.
blk_result bk_large_place_raw(blk_large *large, uint32_t slot, uint32_t text_at, uint32_t *raw_at);

/// The other way round. It goes back to the start of a letter, or of a line break.
blk_result bk_large_place_text(blk_large *large, uint32_t slot, uint32_t raw_at, uint32_t *text_at);

/// The start of the letter that has a place of the document, with all that is known of it.
blk_place bk_large_place_letter(const blk_large *large, uint32_t place);

/// The line of a place of the document, which may be inside of a letter.
uint32_t bk_large_place_line(const blk_large *large, uint32_t place);

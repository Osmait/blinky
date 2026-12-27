// The graphemes of a text: where the cursor can be. `base/grapheme.h` has the rules.
#pragma once

#include "base/units.h"
#include "text/letters.h"
#include "text/reader.h"

/// In a text made on purpose, the letters before may matter up to its start. From so many bytes on
/// it counts as if the text started there, so no key takes too long.
#define BK_GRAPHEME_LOOK_BYTES_MAX 65536U

/// The start of the grapheme that a place is in. If it is already between two, the same place.
bk_byte bk_grapheme_start(const bk_reader *reader, bk_byte place);

/// Where the cursor goes to the right from a place between two graphemes. At the end, it stays.
bk_byte bk_grapheme_after(const bk_reader *reader, bk_byte place);

/// The end of the grapheme that a place is in, or of the next one if it is between two. It is after
/// the place, also in one that is longer than what is looked at, and only the end of the text
/// stays.
bk_byte bk_grapheme_end(const bk_reader *reader, bk_byte place);

/// Where the cursor goes to the left. At the start, it stays.
bk_byte bk_grapheme_before(const bk_reader *reader, bk_byte place);

/// The same three from where some letters are, for a text that is not the one of a document.
bk_byte bk_grapheme_start_at(const bk_letters *place);
bk_byte bk_grapheme_after_at(const bk_letters *place);
bk_byte bk_grapheme_before_at(const bk_letters *place);

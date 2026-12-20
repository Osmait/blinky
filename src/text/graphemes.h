// The graphemes of a text: where the cursor can be. `base/grapheme.h` has the rules.
#pragma once

#include "text/reader.h"

#include <stdint.h>

/// In a text made on purpose, the letters before may matter up to its start. From so many bytes on
/// it counts as if the text started there, so no key takes too long.
#define ED_GRAPHEME_LOOK_BYTES_MAX 65536U

/// The start of the grapheme that a place is in. If it is already between two, the same place.
uint32_t ed_grapheme_start(const ed_reader *reader, uint32_t byte);

/// Where the cursor goes to the right from a place between two graphemes. At the end, it stays.
uint32_t ed_grapheme_after(const ed_reader *reader, uint32_t byte);

/// Where the cursor goes to the left. At the start, it stays.
uint32_t ed_grapheme_before(const ed_reader *reader, uint32_t byte);

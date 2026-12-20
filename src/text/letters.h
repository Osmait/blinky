// Goes over the code points of a text, forwards and backwards. It asks the tree once for each
// piece, and not for each letter.
#pragma once

#include "base/units.h"
#include "text/reader.h"

#include <stdbool.h>
#include <stdint.h>

/// Valid as long as its reader.
typedef struct ed_letters {
    const ed_reader *reader;
    const uint8_t *chunk;
    uint32_t chunk_start; // Where it is in the text.
    uint32_t chunk_bytes;
    ed_byte place; // Always between two letters.
} ed_letters;

/// Starts at a place, for which `ed_reader_is_place` is true.
ed_letters ed_letters_open(const ed_reader *reader, ed_byte place);

/// The letter after the place, and moves over it. False at the end, and nothing changes.
bool ed_letters_next(ed_letters *letters, uint32_t *point);

/// The letter before the place, and moves over it. False at the start, and nothing changes.
bool ed_letters_back(ed_letters *letters, uint32_t *point);

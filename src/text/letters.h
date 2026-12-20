// Goes over the code points of a text, forwards and backwards. It asks the tree once for each
// piece, and not for each letter.
#pragma once

#include "base/units.h"
#include "text/reader.h"

#include <stdbool.h>
#include <stdint.h>

/// Valid as long as its reader.
typedef struct blk_letters {
    const blk_reader *reader;
    const uint8_t *chunk;
    uint32_t chunk_start; // Where it is in the text.
    uint32_t chunk_bytes;
    blk_byte place; // Always between two letters.
} blk_letters;

/// Starts at a place, for which `blk_reader_is_place` is true.
blk_letters blk_letters_open(const blk_reader *reader, blk_byte place);

/// The letter after the place, and moves over it. False at the end, and nothing changes.
bool blk_letters_next(blk_letters *letters, uint32_t *point);

/// The letter before the place, and moves over it. False at the start, and nothing changes.
bool blk_letters_back(blk_letters *letters, uint32_t *point);

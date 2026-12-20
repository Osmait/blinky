// Goes over the code points of a text, forwards and backwards. It asks the tree once for each
// piece, and not for each letter.
#pragma once

#include "base/units.h"
#include "text/reader.h"

#include <stdbool.h>
#include <stdint.h>

/// Valid as long as its reader.
typedef struct bk_letters {
    const bk_reader *reader;
    const uint8_t *chunk;
    uint32_t chunk_start; // Where it is in the text.
    uint32_t chunk_bytes;
    bk_byte place; // Always between two letters.
} bk_letters;

/// Starts at a place, for which `bk_reader_is_place` is true.
bk_letters bk_letters_open(const bk_reader *reader, bk_byte place);

/// The letter after the place, and moves over it. False at the end, and nothing changes.
bool bk_letters_next(bk_letters *letters, uint32_t *point);

/// The letter before the place, and moves over it. False at the start, and nothing changes.
bool bk_letters_back(bk_letters *letters, uint32_t *point);

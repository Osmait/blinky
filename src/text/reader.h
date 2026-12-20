// Reads a text that does not change: the one of now, or the one of a snapshot from any thread.
//
// A place is where the text is cut between two letters, with the sums of everything before it. So
// it is the byte, the line, the code point and the UTF-16 unit at the same time.
#pragma once

#include "base/tree_nodes.h"
#include "base/units.h"
#include "text/blocks.h"

#include <stdbool.h>
#include <stdint.h>

typedef struct blk_reader {
    const blk_tree_nodes *nodes;
    blk_block_places places;
    uint32_t root;
} blk_reader;

/// Some letters in a row.
typedef struct blk_chunk {
    const uint8_t *text; // Valid as long as the reader.
    uint32_t size_bytes; // Zero at the end.
} blk_chunk;

/// The place after the last letter.
blk_tree_sums blk_reader_end(const blk_reader *reader);

/// What follows a byte, up to where its piece ends.
blk_chunk blk_reader_chunk_after(const blk_reader *reader, blk_byte place);

/// What there is before a byte, from where its piece starts.
blk_chunk blk_reader_chunk_before(const blk_reader *reader, blk_byte place);

/// Whether a number that comes from outside is a byte of the text, or its end, and not inside a
/// letter.
bool blk_reader_is_place(const blk_reader *reader, uint64_t byte);

/// The place of a byte for which `blk_reader_is_place` is true.
blk_tree_sums blk_reader_place(const blk_reader *reader, blk_byte place);

/// The last place with up to `goal` of one sum before it. With breaks, where the line starts.
blk_tree_sums blk_reader_locate(const blk_reader *reader, uint32_t sum, uint32_t goal);

/// Copies from a byte as much as fits, and answers how much. It may cut the last letter.
uint64_t blk_reader_copy(const blk_reader *reader, blk_byte place, uint8_t *to, uint64_t to_bytes);

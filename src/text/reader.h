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

typedef struct ed_reader {
    const ed_tree_nodes *nodes;
    ed_block_places places;
    uint32_t root;
} ed_reader;

/// Some letters in a row.
typedef struct ed_chunk {
    const uint8_t *text; // Valid as long as the reader.
    uint32_t size_bytes; // Zero at the end.
} ed_chunk;

/// The place after the last letter.
ed_tree_sums ed_reader_end(const ed_reader *reader);

/// What follows a byte, up to where its piece ends.
ed_chunk ed_reader_chunk_after(const ed_reader *reader, ed_byte place);

/// What there is before a byte, from where its piece starts.
ed_chunk ed_reader_chunk_before(const ed_reader *reader, ed_byte place);

/// Whether a number that comes from outside is a byte of the text, or its end, and not inside a
/// letter.
bool ed_reader_is_place(const ed_reader *reader, uint64_t byte);

/// The place of a byte for which `ed_reader_is_place` is true.
ed_tree_sums ed_reader_place(const ed_reader *reader, ed_byte place);

/// The last place with up to `goal` of one sum before it. With breaks, where the line starts.
ed_tree_sums ed_reader_locate(const ed_reader *reader, uint32_t sum, uint32_t goal);

/// Copies from a byte as much as fits, and answers how much. It may cut the last letter.
uint64_t ed_reader_copy(const ed_reader *reader, ed_byte place, uint8_t *to, uint64_t to_bytes);

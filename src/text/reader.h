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

typedef struct bk_reader {
    const bk_tree_nodes *nodes;
    bk_block_places places;
    uint32_t root;
} bk_reader;

/// Some letters in a row.
typedef struct bk_chunk {
    const uint8_t *text; // Valid as long as the reader.
    uint32_t size_bytes; // Zero at the end.
} bk_chunk;

typedef struct bk_line_bytes {
    uint32_t start;
    uint32_t end;
} bk_line_bytes;

/// The place after the last letter.
bk_tree_sums bk_reader_end(const bk_reader *reader);

/// What follows a byte, up to where its piece ends.
bk_chunk bk_reader_chunk_after(const bk_reader *reader, bk_byte place);

/// The last piece that somebody read, for who goes on a little at a time. It is of one reader:
/// with another one, or with nothing yet, it is all zeros.
typedef struct bk_reader_near {
    bk_chunk chunk;
    uint32_t start;
} bk_reader_near;

/// As `bk_reader_chunk_after`, and it only looks for the piece if it is another one.
bk_chunk bk_reader_chunk_near(const bk_reader *reader, bk_byte place, bk_reader_near *near);

/// What there is before a byte, from where its piece starts.
bk_chunk bk_reader_chunk_before(const bk_reader *reader, bk_byte place);

/// Whether a number that comes from outside is a byte of the text, or its end, and not inside a
/// letter.
bool bk_reader_is_place(const bk_reader *reader, uint64_t byte);

/// The place of a byte for which `bk_reader_is_place` is true.
bk_tree_sums bk_reader_place(const bk_reader *reader, bk_byte place);

/// The last place with up to `goal` of one sum before it. With breaks, where the line starts.
bk_tree_sums bk_reader_locate(const bk_reader *reader, uint32_t sum, uint32_t goal);

/// The bytes of a line, without its break. It costs less than locating where it starts and ends.
bk_line_bytes bk_reader_line(const bk_reader *reader, bk_line line);

/// The same for the line after one that is there, which costs less still.
bk_line_bytes bk_reader_line_next(const bk_reader *reader, bk_line line, bk_line_bytes before);

/// Copies from a byte as much as fits, and answers how much. It may cut the last letter.
uint64_t bk_reader_copy(const bk_reader *reader, bk_byte place, uint8_t *to, uint64_t to_bytes);

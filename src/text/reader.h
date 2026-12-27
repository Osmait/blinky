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
    // Which text it is, for who goes on reading later: another one after each edit, and in another
    // document. A snapshot has the one of its document when it was taken.
    uint32_t number;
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

/// One of the sums of `bk_reader_end`, with a fourth of the work.
uint32_t bk_reader_sum(const bk_reader *reader, uint32_t sum);

/// What follows a byte, up to where its piece ends.
bk_chunk bk_reader_chunk_after(const bk_reader *reader, bk_byte place);

/// The last piece that somebody read, for who goes on a little at a time. It is of one reader:
/// with another one, or with nothing yet, it is all zeros.
typedef struct bk_reader_near {
    bk_chunk chunk;
    const bk_tree_node *leaf; // The one that has the piece, as its item `at`.
    uint32_t start;
    uint32_t at;
} bk_reader_near;

/// As `bk_reader_chunk_after`, and it only looks for the piece if it is another one, and not the
/// next one either.
bk_chunk bk_reader_chunk_near(const bk_reader *reader, bk_byte place, bk_reader_near *near);

/// What there is before a byte, from where its piece starts.
bk_chunk bk_reader_chunk_before(const bk_reader *reader, bk_byte place);

/// Whether a number that comes from outside is a byte of the text, or its end, and not inside a
/// letter.
bool bk_reader_is_place(const bk_reader *reader, uint64_t byte);

/// The same, for who asks about places that are close.
bool bk_reader_is_place_near(const bk_reader *reader, uint64_t byte, bk_reader_near *near);

/// The place of a byte for which `bk_reader_is_place` is true.
bk_tree_sums bk_reader_place(const bk_reader *reader, bk_byte place);

/// The same, from another place of the text that is known. If they are close, it only counts what
/// there is between them.
bk_tree_sums bk_reader_place_from(
    const bk_reader *reader, bk_byte place, const bk_tree_sums *known);

/// The last place with up to `goal` of one sum before it. With breaks, where the line starts.
bk_tree_sums bk_reader_locate(const bk_reader *reader, uint32_t sum, uint32_t goal);

/// The bytes of a line, without its break. It costs less than locating where it starts and ends.
bk_line_bytes bk_reader_line(const bk_reader *reader, bk_line line);

/// The same for the line after one that is there, which costs less still.
bk_line_bytes bk_reader_line_next(const bk_reader *reader, bk_line line, bk_line_bytes before);

/// The last line that somebody asked for. A command that changes every line asks many things of
/// each one, and to find it goes down the tree. It is of one reader, and with nothing yet it is all
/// zeros.
typedef struct bk_reader_seen {
    bk_reader_near near;  // Where the line starts, or something that was read of it.
    bk_reader_near ahead; // Where its end was found.
    bk_line_bytes bytes;
    uint32_t line;
    bool has_line;
} bk_reader_seen;

/// As `bk_reader_line`, and it costs little for the same line and for the next one.
bk_line_bytes bk_reader_line_seen(const bk_reader *reader, bk_line line, bk_reader_seen *seen);

/// Copies from a byte as much as fits, and answers how much. It may cut the last letter.
uint64_t bk_reader_copy(const bk_reader *reader, bk_byte place, uint8_t *to, uint64_t to_bytes);

/// The same, for who already has a piece close to that place.
uint64_t bk_reader_copy_near(
    const bk_reader *reader, bk_byte place, uint8_t *to, uint64_t to_bytes, bk_reader_near *near);

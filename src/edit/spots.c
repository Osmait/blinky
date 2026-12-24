#include "edit/spots.h"

#include "base/assert.h"
#include "base/units.h"
#include "base/utf8.h"
#include "edit/cursor.h"
#include "text/blocks.h"
#include "text/positions.h"
#include "text/reader.h"

#include <stddef.h>
#include <stdint.h>

// Farther than this, going down the tree costs less than reading.
#define WALK_BYTES 1024U

uint64_t bk_spot_byte(const bk_reader *reader, bk_spot spot) {
    BK_ASSERT(reader != NULL);
    BK_ASSERT(spot.line.at < UINT32_MAX);
    return (uint64_t)bk_line_start(reader, spot.line).of[BK_SUM_BYTES] + spot.column;
}

bk_spot bk_spot_at(const bk_reader *reader, uint64_t byte) {
    BK_ASSERT(byte <= UINT32_MAX);
    BK_ASSERT(bk_reader_is_place(reader, byte));
    const bk_tree_sums place = bk_reader_place(reader, (bk_byte){(uint32_t)byte});
    const bk_line line = {place.of[BK_SUM_BREAKS]};
    const uint32_t start = bk_line_start(reader, line).of[BK_SUM_BYTES];
    BK_ASSERT(start <= byte);
    return (bk_spot){.line = line, .column = (uint32_t)byte - start};
}

bk_spot bk_spot_next(const bk_reader *reader, uint64_t byte, bk_spots_walk *walk) {
    BK_ASSERT(byte <= UINT32_MAX);
    BK_ASSERT(walk->spot.column <= walk->byte);
    if (byte < walk->byte || byte - walk->byte > WALK_BYTES) {
        walk->spot = bk_spot_at(reader, byte);
        walk->byte = byte;
        return walk->spot;
    }
    for (uint32_t piece = 0; walk->byte < byte; piece += 1) {
        BK_ASSERT(piece <= 2U * WALK_BYTES); // Each turn goes over a letter at least.
        const bk_byte place = {(uint32_t)walk->byte};
        const bk_chunk chunk = bk_reader_chunk_near(reader, place, &walk->near);
        BK_ASSERT(chunk.size_bytes > 0);
        const uint64_t left = byte - walk->byte;
        const uint32_t size = chunk.size_bytes < left ? chunk.size_bytes : (uint32_t)left;
        const uint32_t found = (uint32_t)bk_utf8_find_byte(chunk.text, size, '\n');
        if (found == size) {
            walk->spot.column += size;
            walk->byte += size;
            continue;
        }
        walk->spot = (bk_spot){.line = {walk->spot.line.at + 1U}, .column = 0};
        walk->byte += found + 1U;
    }
    BK_ASSERT(bk_reader_is_place_near(reader, byte, &walk->near));
    return walk->spot;
}

bk_spot bk_spot_in_units(const bk_reader *reader, bk_spot spot) {
    const bk_tree_sums start = bk_line_start(reader, spot.line);
    const bk_byte byte = {start.of[BK_SUM_BYTES] + spot.column};
    const uint32_t units = bk_reader_place(reader, byte).of[BK_SUM_UNITS];
    BK_ASSERT(units >= start.of[BK_SUM_UNITS]);
    BK_ASSERT(units - start.of[BK_SUM_UNITS] <= spot.column);
    return (bk_spot){.line = spot.line, .column = units - start.of[BK_SUM_UNITS]};
}

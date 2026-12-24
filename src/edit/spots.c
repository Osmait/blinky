#include "edit/spots.h"

#include "base/assert.h"
#include "base/units.h"
#include "edit/cursor.h"
#include "text/blocks.h"
#include "text/positions.h"
#include "text/reader.h"

#include <stddef.h>
#include <stdint.h>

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

bk_spot bk_spot_in_units(const bk_reader *reader, bk_spot spot) {
    const bk_tree_sums start = bk_line_start(reader, spot.line);
    const bk_byte byte = {start.of[BK_SUM_BYTES] + spot.column};
    const uint32_t units = bk_reader_place(reader, byte).of[BK_SUM_UNITS];
    BK_ASSERT(units >= start.of[BK_SUM_UNITS]);
    BK_ASSERT(units - start.of[BK_SUM_UNITS] <= spot.column);
    return (bk_spot){.line = spot.line, .column = units - start.of[BK_SUM_UNITS]};
}

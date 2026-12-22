#include "view/lanes.h"

#include "base/assert.h"
#include "base/units.h"
#include "text/blocks.h"
#include "text/marks.h"
#include "text/positions.h"
#include "text/reader.h"
#include "view/decorations.h"

#include <stdint.h>

static bk_decorations_filter glyphs_only(const bk_decorations_filter *filter) {
    bk_decorations_filter glyphs = *filter;
    glyphs.paint = BK_PAINT_GLYPH;
    BK_ASSERT((glyphs.paint & ~BK_PAINT_ALL) == 0);
    BK_ASSERT((glyphs.without & ~BK_DECORATION_FLAGS) == 0);
    return glyphs;
}

static uint32_t lanes_in(
    const bk_decorations *decorations, bk_mark_range range, const bk_decorations_filter *glyphs) {
    BK_ASSERT(range.start <= range.end);
    BK_ASSERT(glyphs->paint == BK_PAINT_GLYPH);
    bk_decorations_walk walk = bk_decorations_search(decorations, range, glyphs);
    bk_decoration_found each;
    uint32_t lanes = 0;
    while (bk_decorations_next(decorations, &walk, &each)) {
        BK_ASSERT(each.decoration.lane < BK_LANES_MAX);
        lanes |= 1U << each.decoration.lane;
    }
    return lanes;
}

static uint32_t lanes_always(
    const bk_decorations *decorations, const bk_decorations_filter *glyphs) {
    bk_decorations_walk walk = bk_decorations_search(
        decorations, (bk_mark_range){.start = 0, .end = UINT32_MAX}, glyphs);
    bk_decoration_found each;
    uint32_t lanes = 0;
    while (bk_decorations_next(decorations, &walk, &each)) {
        BK_ASSERT(each.decoration.lane < BK_LANES_MAX);
        if ((each.decoration.flags & BK_DECORATION_KEEPS_LANE) == 0) continue;
        lanes |= 1U << each.decoration.lane;
    }
    BK_ASSERT(lanes < (1U << BK_LANES_MAX));
    return lanes;
}

bk_lanes bk_lanes_of(const bk_decorations *decorations, const bk_reader *reader,
    const bk_decorations_filter *filter) {
    const bk_decorations_filter glyphs = glyphs_only(filter);
    bk_lanes lanes = {.always = lanes_always(decorations, &glyphs), .count = 1};
    // After the last line of each lane, of the ones that started. They come by their start, and the
    // most of them together are where one starts.
    uint32_t ends[BK_LANES_MAX] = {0};
    bk_decorations_walk walk = bk_decorations_search(
        decorations, (bk_mark_range){.start = 0, .end = UINT32_MAX}, &glyphs);
    bk_decoration_found each;
    while (bk_decorations_next(decorations, &walk, &each)) {
        const uint32_t lane = each.decoration.lane;
        BK_ASSERT(lane < BK_LANES_MAX);
        const uint32_t first =
            bk_reader_place(reader, (bk_byte){each.range.start}).of[BK_SUM_BREAKS];
        const uint32_t end = bk_reader_place(reader, (bk_byte){each.range.end}).of[BK_SUM_BREAKS] +
                             1U;
        if (end > ends[lane]) ends[lane] = end;
        uint32_t count = 0;
        for (uint32_t index = 0; index < BK_LANES_MAX; index += 1) {
            const uint32_t is_always = (lanes.always >> index) & 1U;
            count += ends[index] > first ? 1U : is_always;
        }
        BK_ASSERT(count > 0);
        if (count > lanes.count) lanes.count = count;
    }
    return lanes;
}

uint32_t bk_lanes_at(const bk_decorations *decorations, const bk_reader *reader, bk_line line,
    const bk_decorations_filter *filter, uint32_t always) {
    BK_ASSERT(always < (1U << BK_LANES_MAX));
    BK_ASSERT(line.at < bk_line_count(reader));
    const bk_mark_range range = {.start = bk_line_start(reader, line).of[BK_SUM_BYTES],
        .end = bk_line_end(reader, line).of[BK_SUM_BYTES]};
    const bk_decorations_filter glyphs = glyphs_only(filter);
    return always | lanes_in(decorations, range, &glyphs);
}

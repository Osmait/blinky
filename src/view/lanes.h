// The lanes of the margin where the glyphs are: a breakpoint and the result of a test may be side
// by side in one line. In Monaco, `GlyphMarginLanesModel`.
#pragma once

#include "base/units.h"
#include "text/reader.h"
#include "view/decorations.h"

#include <stdint.h>

/// `lane` of a decoration with `BK_PAINT_GLYPH` is less than this.
#define BK_LANES_MAX 8U

typedef struct bk_lanes {
    uint32_t always; // A bit for each lane that every line has: `BK_DECORATION_KEEPS_LANE`.
    uint32_t count;  // The most that some line has. At least one.
} bk_lanes;

/// `paint` of the filter is not read.
bk_lanes bk_lanes_of(const bk_decorations *decorations, const bk_reader *reader,
    const bk_decorations_filter *filter);

/// A bit for each lane that a line has, and zero if it has none. Monaco takes that as the lane in
/// the center.
uint32_t bk_lanes_at(const bk_decorations *decorations, const bk_reader *reader, bk_line line,
    const bk_decorations_filter *filter, uint32_t always);

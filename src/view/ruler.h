// The ruler next to the scroll bar: all the text in a few pixels, with a mark where the decorations
// with `BK_PAINT_RULER` are. It keeps nothing. In Monaco, `DecorationsOverviewRuler`.
#pragma once

#include "text/marks.h"
#include "view/decorations.h"
#include "view/scroll.h"

#include <stdint.h>

typedef struct bk_ruler_options {
    uint32_t height;     // Pixels, up to `BK_HEIGHT_MAX`.
    uint32_t height_min; // Of a mark. Not zero, and not more than `height`.
} bk_ruler_options;

/// Pixels of the ruler.
typedef struct bk_ruler_part {
    uint32_t from;
    uint32_t to;
} bk_ruler_part;

typedef struct bk_ruler_mark {
    bk_ruler_part part;
    uint32_t look;
    int32_t order;
    uint8_t lane;
} bk_ruler_mark;

/// Where something is, from one height to another of the ones that `bk_scroll_height` counts.
/// `total` is all of it.
bk_ruler_part bk_ruler_part_of(
    const bk_ruler_options *options, uint64_t total, uint64_t top, uint64_t bottom);

/// Where a part of the text is, as a cursor.
bk_ruler_part bk_ruler_range(
    const bk_scroll *scroll, const bk_ruler_options *options, bk_mark_range range);

/// The marks of the decorations, the ones that are painted first at the start. The ones of a look
/// and a lane that touch are one. Gives how many there are, which may be more than there is room
/// for. `paint` of the filter is not read.
uint32_t bk_ruler_marks(const bk_scroll *scroll, const bk_ruler_options *options,
    const bk_decorations *decorations, const bk_decorations_filter *filter, bk_ruler_mark *found,
    uint32_t found_max);

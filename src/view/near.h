// The text that is on the screen or close to it: what an app asks its servers about, such as the
// hints of the lines, before a person gets there. `getVisibleRangesPlusViewportAboveBelow` of
// Monaco, and what `InlayHintsController` adds to it.
#pragma once

#define BLK_UNSTABLE
#include "blinky.h"

#include "view/projection.h"
#include "view/scroll.h"

#include <stdint.h>

/// Another screen above and another one below, of 20 rows at least, without the lines that are
/// hidden. Then `lines_more` before and after each range, hidden or not, and the ranges that touch
/// are one. Writes as many as fit, from the first one, and answers how many there are.
uint32_t bk_near_ranges(bk_scroll *scroll, bk_projection *projection, uint32_t lines_more,
    blk_range *ranges, uint32_t ranges_max);

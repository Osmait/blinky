// Moves the screen until some selections are seen, in both directions: `onRevealRangeRequest` and
// the horizontal reveal of `ViewLines` in Monaco. `scroll.h` has the numbers, and this finds where
// the letters are.
#pragma once

#include "edit/cursor.h"
#include "view/row_order.h"
#include "view/scroll.h"

#include <stdbool.h>
#include <stdint.h>

/// Room for the letters of one row. What is after it counts as its end, as in what is painted.
typedef struct bk_row_room {
    uint8_t *text;
    uint32_t bytes_max;
    uint32_t units;      // Of a width, in each pixel.
    bk_row_order *order; // Of the rows in two directions, already started. Or NULL.
} bk_row_room;

typedef struct bk_showing {
    const bk_selection *selections; // Of the text, in any order. At least one.
    uint32_t count;
    uint32_t aside; // Of the only one, if it is empty: on which side of a cut it is.
    bk_scroll_kind kind;
    uint32_t space_left;
    uint32_t space_right; // `revealHorizontalRightPadding`, in pixels.
    bool is_cursors;      // All of them, and if they do not fit nothing moves. Or else, only one.
    bool is_minimal;
    bool is_mouse;
    bool is_vertical; // Nothing moves sideways.
} bk_showing;

/// What is measured may be rough after it, and then where the screen is means nothing.
void bk_showing_do(
    bk_scroll *scroll, const bk_showing *showing, const bk_row_room *room, bool *is_rough);

/// Pixels of a width, to the closest one.
uint32_t bk_pixels_of(uint64_t width, uint32_t units);

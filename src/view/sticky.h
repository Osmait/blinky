// The lines that stay at the top while what they start is seen under them: `StickyScrollController`
// of Monaco. They come from a list of folds, which may be the ones of the editor or the outline
// that the app gave. Nothing is kept: a frame asks for them.
#pragma once

#include "language/fold_ranges.h"
#include "view/projection.h"

#include <stdint.h>

#define BK_STICKY_MAX 20U // `stickyScroll.maxLineCount`.

typedef struct bk_sticky_line {
    uint32_t line;
    uint32_t end_line; // The last one of what it starts.
    /// Pixels from the top of the screen. The last one goes up when what it starts is ending, so it
    /// may be over the one before.
    int32_t top;
    uint32_t height; // Of its first row, which is the one that is painted.
} bk_sticky_line;

/// Up to `count_max` of them, from the outside in. `top` is where the screen starts, measured as in
/// `vertical.h`. The folds are nested, as `bk_fold_list_nest` leaves them.
uint32_t bk_sticky_find(bk_projection *projection, const bk_fold_list *folds, uint64_t top,
    uint32_t count_max, bk_sticky_line lines[BK_STICKY_MAX]);

/// How many there may be in a screen: `maxLineCount`, and a quarter of it.
uint32_t bk_sticky_max(uint32_t lines_max, uint32_t screen_height, uint32_t row_height);

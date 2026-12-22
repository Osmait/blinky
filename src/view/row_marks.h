// Which decorations a row has, and where they are in it. It reads the line that the projection has
// at hand: the one of the last `bk_projection_row`.
#pragma once

#include "text/marks.h"
#include "view/decorations.h"
#include "view/projection.h"
#include "view/row_pieces.h"

#include <stdbool.h>
#include <stdint.h>

#define BK_ROW_STARTS (1U << 0U) // It starts in this row, and not in one before.
#define BK_ROW_ENDS (1U << 1U)
// Its flags say that it is not painted over a comment or a string, and it is over one.
#define BK_ROW_IS_HIDDEN (1U << 2U)

/// A decoration, or a part of it.
typedef struct bk_row_decoration {
    bk_row_range range;
    bk_decoration decoration;
    uint32_t row_flags; // BK_ROW_...
} bk_row_decoration;

/// A part of the text in the row, or false if it has nothing there. Where two rows meet, it starts
/// in the second one and ends in the first one, and if it is empty it is in the second one.
bool bk_row_range_of(const bk_projection *projection, const bk_view_row *row, bk_mark_range range,
    bk_row_decoration *found);

/// The decorations of the row, the ones that are painted first at the start. Gives how many there
/// are, which may be more than there is room for.
uint32_t bk_row_decorations_find(const bk_projection *projection, const bk_view_row *row,
    const bk_decorations *decorations, const bk_decorations_filter *filter,
    bk_row_decoration *found, uint32_t found_max);

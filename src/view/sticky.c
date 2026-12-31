#include "view/sticky.h"

#include "base/assert.h"
#include "base/units.h"
#include "edit/rows.h"
#include "language/fold_ranges.h"
#include "text/document.h"
#include "text/reader.h"
#include "view/heights.h"
#include "view/projection.h"
#include "view/vertical.h"

#include <stdbool.h>
#include <stddef.h>
#include <stdint.h>

uint32_t bk_sticky_max(uint32_t lines_max, uint32_t screen_height, uint32_t row_height) {
    BK_ASSERT(row_height > 0);
    BK_ASSERT(screen_height <= BK_HEIGHT_MAX);
    // Rounded as Monaco does, with half a row up.
    const uint32_t quarter = (screen_height + (row_height * 2U)) / (row_height * 4U);
    const uint32_t most = lines_max < BK_STICKY_MAX ? lines_max : BK_STICKY_MAX;
    return quarter < most ? quarter : most;
}

// The one that has a line and is directly inside of another one, or `BK_FOLD_NONE`.
static uint32_t fold_inside(const bk_fold_list *folds, uint32_t around, uint32_t line) {
    BK_ASSERT(around == BK_FOLD_NONE || around < folds->count);
    uint32_t found = bk_fold_list_find(folds, line);
    while (found != BK_FOLD_NONE) {
        const uint32_t parent = bk_fold_list_parent(folds, found);
        if (parent == around) return found;
        BK_ASSERT(parent == BK_FOLD_NONE || parent < found);
        found = parent;
    }
    return BK_FOLD_NONE;
}

typedef struct sticky_lines {
    uint32_t above; // The last line that starts before a height.
    uint32_t below; // The first one that ends there or after it.
} sticky_lines;

static sticky_lines sticky_lines_at(bk_projection *projection, uint64_t height) {
    BK_ASSERT(height > 0);
    const bk_vertical_spot spot = bk_vertical_at(projection, height - 1U);
    const uint32_t below = bk_projection_row(projection, spot.row).line;
    // In a zone, the row is the one after it.
    const bool is_between = spot.zone != BK_NO_ZONE;
    uint32_t above = below;
    if (is_between && spot.row > 0) above = bk_projection_row(projection, spot.row - 1U).line;
    if (is_between && spot.row == 0) above = UINT32_MAX;
    BK_ASSERT(above == UINT32_MAX || above <= below);
    return (sticky_lines){.above = above, .below = below};
}

// Where the last row of a line ends. If it is hidden, the one of the line that is seen before it.
static uint64_t line_bottom(bk_projection *projection, uint32_t line) {
    const uint32_t seen = bk_projection_line_seen(projection, line, true);
    BK_ASSERT(seen != UINT32_MAX);
    BK_ASSERT(seen <= line);
    const bk_reader reader = bk_document_reader(projection->document);
    const bk_byte end = {bk_reader_line(&reader, (bk_line){seen}).end};
    const uint32_t row = bk_projection_place_of(projection, end, BK_AFFINITY_RIGHT).row;
    const bk_box box = bk_vertical_row(projection, row);
    return box.top + box.height;
}

// Of its first row, which may have a height of its own.
static uint32_t line_height(bk_projection *projection, uint32_t line) {
    BK_ASSERT(bk_projection_is_seen(projection, (bk_line){line}));
    if (projection->heights.tall.count == 0) return projection->row_height;
    const bk_reader reader = bk_document_reader(projection->document);
    const bk_byte start = {bk_reader_line(&reader, (bk_line){line}).start};
    const uint32_t row = bk_projection_place_of(projection, start, BK_AFFINITY_NONE).row;
    const uint32_t height = bk_vertical_row(projection, row).height;
    BK_ASSERT(height > 0);
    return height;
}

// Its first line is hidden, and all of it is too but for the line after what hides it.
uint32_t bk_sticky_find(bk_projection *projection, const bk_fold_list *folds, uint64_t top,
    uint32_t count_max, bk_sticky_line lines[BK_STICKY_MAX]) {
    BK_ASSERT(count_max <= BK_STICKY_MAX);
    BK_ASSERT(folds->count <= folds->count_max);
    uint32_t around = BK_FOLD_NONE;
    uint32_t count = 0;
    uint32_t used = 0; // Pixels of the ones that there are.
    while (count < count_max && top + used > 0) {
        const uint64_t height = top + used;
        const sticky_lines at = sticky_lines_at(projection, height);
        if (at.above == UINT32_MAX) break;
        const uint32_t found = fold_inside(folds, around, at.above);
        if (found == BK_FOLD_NONE) break;
        const bk_fold_range fold = bk_fold_list_at(folds, found);
        if (fold.end_line < at.below) break;
        // An edit may leave two that start in one line, until the steps look for them again.
        const bool is_there = count > 0 && lines[count - 1U].line >= fold.start_line;
        if (is_there || !bk_projection_is_seen(projection, (bk_line){fold.start_line})) {
            around = found; // It has no row to paint, and one inside of it may have it.
            continue;
        }
        const uint64_t bottom = line_bottom(projection, fold.end_line);
        // It goes up with the end of what it starts.
        const uint32_t own_height = line_height(projection, fold.start_line);
        const uint64_t own_bottom = height + own_height;
        const uint64_t up = own_bottom > bottom ? own_bottom - bottom : 0;
        lines[count] = (bk_sticky_line){.line = fold.start_line,
            .end_line = fold.end_line,
            .top = (int32_t)used - (int32_t)up,
            .height = own_height};
        count += 1;
        used += own_height;
        around = found;
    }
    return count;
}

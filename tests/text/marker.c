#include "text/marker.h"

#include "base/tree_nodes.h"
#include "text/anchors.h"
#include "text/blocks.h"
#include "text/change.h"

#include <stdbool.h>
#include <stdint.h>

typedef enum marker_rule {
    MARKER_STAYS,
    MARKER_MOVES,
    MARKER_BY_SIDE,
} marker_rule;

// `adjustMarkerBeforeColumn` of Monaco: whether the marker is before that place.
static bool marker_is_before(uint32_t marker, bk_side side, uint32_t place, marker_rule rule) {
    if (marker != place) return marker < place;
    if (rule == MARKER_BY_SIDE) return side == BK_SIDE_BEFORE;
    return rule == MARKER_STAYS;
}

uint32_t marker_move(uint32_t marker, bk_side side, const bk_change *change, bool moves_all) {
    const uint32_t start = change->start.of[BK_SUM_UNITS];
    const uint32_t end = change->end_old.of[BK_SUM_UNITS];
    const uint32_t deleted = end - start;
    const uint32_t inserted = change->end_new.of[BK_SUM_UNITS] - start;
    const uint32_t common = deleted < inserted ? deleted : inserted;
    marker_rule rule = deleted > 0 ? MARKER_STAYS : MARKER_BY_SIDE;
    if (moves_all) rule = MARKER_MOVES;
    if (marker_is_before(marker, side, start, rule)) return marker;
    if (common > 0 && !moves_all) {
        rule = deleted > inserted ? MARKER_STAYS : MARKER_BY_SIDE;
        if (marker_is_before(marker, side, start + common, rule)) return marker;
    }
    rule = moves_all ? MARKER_MOVES : MARKER_BY_SIDE;
    if (marker_is_before(marker, side, end, rule)) return start + inserted;
    return marker + inserted - deleted;
}

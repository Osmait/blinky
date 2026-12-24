#include "edit/cursor.h"

#include "base/assert.h"
#include "base/units.h"

#include <stdbool.h>
#include <stddef.h>
#include <stdint.h>

int32_t bk_spot_compare(bk_spot a, bk_spot b) {
    BK_ASSERT(a.line.at < UINT32_MAX);
    BK_ASSERT(b.line.at < UINT32_MAX);
    if (a.line.at != b.line.at) return a.line.at < b.line.at ? -1 : 1;
    if (a.column != b.column) return a.column < b.column ? -1 : 1;
    return 0;
}

bool bk_spot_is_same(bk_spot a, bk_spot b) {
    BK_ASSERT(a.line.at < UINT32_MAX);
    const bool is_same = a.line.at == b.line.at && a.column == b.column;
    BK_ASSERT(is_same == (bk_spot_compare(a, b) == 0));
    return is_same;
}

uint64_t bk_spot_hash(uint64_t hash, bk_spot spot) {
    const uint64_t key = ((uint64_t)spot.line.at << 32U) | spot.column;
    BK_ASSERT(key >> 32U == spot.line.at);
    BK_ASSERT((uint32_t)key == spot.column);
    return (hash ^ (hash >> 32U) ^ key) * 0x9E3779B97F4A7C15ULL;
}

bk_spot bk_selection_first(const bk_selection *selection) {
    BK_ASSERT(selection->anchor.line.at < UINT32_MAX);
    BK_ASSERT(selection != NULL);
    const bool is_forward = bk_spot_compare(selection->anchor, selection->place) <= 0;
    return is_forward ? selection->anchor : selection->place;
}

bk_spot bk_selection_last(const bk_selection *selection) {
    BK_ASSERT(selection->place.line.at < UINT32_MAX);
    BK_ASSERT(selection != NULL);
    const bool is_forward = bk_spot_compare(selection->anchor, selection->place) <= 0;
    return is_forward ? selection->place : selection->anchor;
}

bool bk_selection_is_empty(const bk_selection *selection) {
    BK_ASSERT(selection != NULL);
    BK_ASSERT(selection->anchor.line.at < UINT32_MAX);
    return bk_spot_is_same(selection->anchor, selection->place);
}

bk_cursor bk_cursor_of(bk_selection selection) {
    BK_ASSERT(selection.anchor.line.at < UINT32_MAX);
    BK_ASSERT(selection.place.line.at < UINT32_MAX);
    return (bk_cursor){
        .start_first = selection.anchor,
        .start_last = selection.anchor,
        .place = selection.place,
        .start_leftover = 0,
        .leftover = 0,
        .start_kind = BK_START_LETTER,
    };
}

bk_selection bk_cursor_selection(const bk_cursor *cursor) {
    BK_ASSERT(cursor != NULL);
    BK_ASSERT(bk_spot_compare(cursor->start_first, cursor->start_last) <= 0);
    // Monaco: `SingleCursorState._computeSelection`.
    const bool is_start_empty = bk_spot_is_same(cursor->start_first, cursor->start_last);
    if (is_start_empty || bk_spot_compare(cursor->place, cursor->start_first) > 0) {
        return (bk_selection){.anchor = cursor->start_first, .place = cursor->place};
    }
    return (bk_selection){.anchor = cursor->start_last, .place = cursor->place};
}

bool bk_cursor_has_selection(const bk_cursor *cursor) {
    BK_ASSERT(bk_spot_compare(cursor->start_first, cursor->start_last) <= 0);
    BK_ASSERT(cursor != NULL);
    const bk_selection selection = bk_cursor_selection(cursor);
    if (!bk_selection_is_empty(&selection)) return true;
    return !bk_spot_is_same(cursor->start_first, cursor->start_last);
}

bool bk_cursor_is_same(const bk_cursor *a, const bk_cursor *b) {
    BK_ASSERT(a != NULL);
    BK_ASSERT(b != NULL);
    if (a->start_kind != b->start_kind || a->leftover != b->leftover) return false;
    if (a->start_leftover != b->start_leftover) return false;
    return bk_spot_is_same(a->start_first, b->start_first) &&
           bk_spot_is_same(a->start_last, b->start_last) && bk_spot_is_same(a->place, b->place);
}

bk_cursor bk_cursor_moved(
    const bk_cursor *cursor, bool is_selecting, bk_spot spot, int32_t leftover) {
    BK_ASSERT(cursor != NULL);
    BK_ASSERT(spot.line.at < UINT32_MAX);
    if (is_selecting) {
        bk_cursor moved = *cursor;
        moved.place = spot;
        moved.first_aside = 0;
        moved.last_aside = 0;
        moved.aside = 0;
        moved.leftover = leftover;
        return moved;
    }
    return (bk_cursor){
        .start_first = spot,
        .start_last = spot,
        .place = spot,
        .start_leftover = leftover,
        .leftover = leftover,
        .start_kind = BK_START_LETTER,
    };
}

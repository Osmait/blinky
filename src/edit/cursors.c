#include "edit/cursors.h"

#include "base/arena.h"
#include "base/assert.h"
#include "base/seen.h"
#include "edit/cursor.h"
#include "edit/spots.h"
#include "text/reader.h"

#include <stdalign.h>
#include <stdbool.h>
#include <stddef.h>
#include <stdint.h>

bk_cursors bk_cursors_create(bk_arena *arena, uint32_t count_max) {
    BK_ASSERT(count_max > 0);
    BK_ASSERT(count_max < UINT32_MAX / 2U);
    bk_cursors cursors = {.count_max = count_max};
    const uint64_t count = count_max;
    cursors.cursors = bk_arena_take(arena, sizeof(bk_cursor) * count, alignof(bk_cursor));
    cursors.next = bk_arena_take(arena, sizeof(bk_cursor) * count, alignof(bk_cursor));
    cursors.order = bk_arena_take(arena, sizeof(uint32_t) * count, alignof(uint32_t));
    cursors.is_gone = bk_arena_take(arena, count, 1);
    if (!bk_arena_is_measuring(arena)) bk_cursors_reset(&cursors);
    return cursors;
}

void bk_cursors_reset(bk_cursors *cursors) {
    BK_ASSERT(cursors->count_max > 0);
    const bk_spot start = {.line = {0}, .column = 0};
    cursors->cursors[0] = bk_cursor_of((bk_selection){.anchor = start, .place = start});
    cursors->count = 1;
    cursors->last_added = 0;
    cursors->next_count = 0;
    cursors->next_dropped = 0;
    BK_ASSERT(cursors->count <= cursors->count_max);
}

void bk_cursors_next_start(bk_cursors *cursors) {
    BK_ASSERT(cursors->count > 0);
    BK_ASSERT(cursors->count <= cursors->count_max);
    cursors->next_count = 0;
    cursors->next_dropped = 0;
}

void bk_cursors_next_add(bk_cursors *cursors, bk_cursor cursor) {
    BK_ASSERT(cursors->next_count <= cursors->count_max);
    BK_ASSERT(cursor.place.line.at < UINT32_MAX);
    if (cursors->next_count == cursors->count_max) {
        cursors->next_dropped += 1;
        return;
    }
    cursors->next[cursors->next_count] = cursor;
    cursors->next_count += 1;
}

void bk_cursors_next_each(bk_cursors *cursors, uint32_t each) {
    BK_ASSERT(each == 1U || each == 2U);
    BK_ASSERT(cursors->count <= cursors->count_max);
    const uint64_t wanted = (uint64_t)cursors->count * each;
    const bool is_over = wanted > cursors->count_max;
    cursors->next_count = is_over ? cursors->count_max : (uint32_t)wanted;
    cursors->next_dropped = (uint32_t)(wanted - cursors->next_count);
}

void bk_cursors_next_put(bk_cursors *cursors, uint32_t at, bk_cursor cursor) {
    BK_ASSERT(cursors->next_count > 0);
    BK_ASSERT(at < cursors->next_count + cursors->next_dropped);
    if (at < cursors->next_count) cursors->next[at] = cursor;
}

void bk_cursors_resize(bk_cursors *cursors, uint32_t count) {
    BK_ASSERT(count > 0);
    BK_ASSERT(count <= cursors->count_max);
    if (count > cursors->count) cursors->last_added = count - 1U;
    if (cursors->last_added >= count) cursors->last_added = count - 1U;
    cursors->count = count;
}

uint32_t bk_cursors_take(bk_cursors *cursors, uint32_t limit) {
    BK_ASSERT(cursors->next_count > 0);
    BK_ASSERT(limit > 0);
    uint32_t count = cursors->next_count < limit ? cursors->next_count : limit;
    const uint32_t left_out = (cursors->next_count - count) + cursors->next_dropped;
    bk_cursors_resize(cursors, count);
    for (uint32_t index = 0; index < count; index += 1) {
        cursors->cursors[index] = cursors->next[index];
    }
    cursors->next_count = 0;
    cursors->next_dropped = 0;
    return left_out;
}

uint32_t bk_cursors_last_added(const bk_cursors *cursors) {
    BK_ASSERT(cursors->count > 0);
    BK_ASSERT(cursors->last_added < cursors->count);
    return cursors->count == 1 ? 0 : cursors->last_added;
}

// The order of `Range.compareRangesUsingStarts`, and then the order of the cursors, as a sort that
// keeps it would give.
static bool cursors_is_before(const bk_cursors *cursors, uint32_t a, uint32_t b) {
    BK_ASSERT(a < cursors->count);
    BK_ASSERT(b < cursors->count);
    const bk_selection first = bk_cursor_selection(&cursors->cursors[a]);
    const bk_selection second = bk_cursor_selection(&cursors->cursors[b]);
    int32_t order = bk_spot_compare(bk_selection_first(&first), bk_selection_first(&second));
    if (order == 0) order = bk_spot_compare(bk_selection_last(&first), bk_selection_last(&second));
    BK_ASSERT(a != b);
    return order == 0 ? a < b : order < 0;
}

static void cursors_sift(bk_cursors *cursors, uint32_t root, uint32_t count) {
    BK_ASSERT(root < count);
    BK_ASSERT(count <= cursors->count);
    uint32_t *order = cursors->order;
    for (uint32_t at = root; (at * 2U) + 1U < count;) {
        uint32_t child = (at * 2U) + 1U;
        if (child + 1U < count && cursors_is_before(cursors, order[child], order[child + 1U])) {
            child += 1U;
        }
        if (!cursors_is_before(cursors, order[at], order[child])) return;
        const uint32_t swapped = order[at];
        order[at] = order[child];
        order[child] = swapped;
        at = child;
    }
}

// Whether they are in order already, or all of them the other way around, which it turns. Nearly
// always they are.
static bool cursors_was_sorted(bk_cursors *cursors) {
    const uint32_t count = cursors->count;
    BK_ASSERT(count > 1);
    BK_ASSERT(cursors->order != NULL);
    const bool is_down = cursors_is_before(cursors, 1, 0);
    for (uint32_t index = 1; index < count; index += 1) {
        if (cursors_is_before(cursors, index, index - 1U) != is_down) return false;
    }
    for (uint32_t index = 0; index < count; index += 1) {
        cursors->order[index] = is_down ? count - 1U - index : index;
    }
    return true;
}

// A heap sort: it needs no more room, and takes n log n with any order.
static void cursors_sort(bk_cursors *cursors) {
    const uint32_t count = cursors->count;
    BK_ASSERT(count > 1);
    if (cursors_was_sorted(cursors)) return;
    for (uint32_t index = 0; index < count; index += 1) cursors->order[index] = index;
    for (uint32_t root = count / 2U; root > 0; root -= 1) cursors_sift(cursors, root - 1U, count);
    for (uint32_t end = count - 1U; end > 0; end -= 1) {
        const uint32_t largest = cursors->order[0];
        cursors->order[0] = cursors->order[end];
        cursors->order[end] = largest;
        cursors_sift(cursors, 0, end);
    }
    BK_ASSERT(!cursors_is_before(cursors, cursors->order[1], cursors->order[0]));
}

void bk_cursors_order(bk_cursors *cursors) {
    BK_ASSERT(cursors->count > 0);
    BK_ASSERT(cursors->count <= cursors->count_max);
    if (cursors->count == 1) {
        cursors->order[0] = 0;
        return;
    }
    cursors_sort(cursors);
}

static bool cursors_overlap(const bk_selection *first, const bk_selection *second) {
    BK_ASSERT(first != NULL);
    BK_ASSERT(second != NULL);
    const bk_spot start = bk_selection_first(second);
    const bk_spot end = bk_selection_last(first);
    if (bk_selection_is_empty(first) || bk_selection_is_empty(second)) {
        return bk_spot_compare(start, end) <= 0;
    }
    return bk_spot_compare(start, end) < 0;
}

static bool cursors_is_forward(const bk_selection *selection) {
    BK_ASSERT(selection->anchor.line.at < UINT32_MAX);
    BK_ASSERT(selection != NULL);
    const bk_spot first = bk_selection_first(selection);
    return bk_spot_is_same(selection->anchor, first);
}

// The loser joins the winner. When nothing changes and the loser was the last added, Monaco gives
// that role to the cursor just before it.
static void cursors_join_two(bk_cursors *cursors, uint32_t winner, uint32_t loser) {
    BK_SEEN(CURSORS_JOINED);
    BK_ASSERT(loser < cursors->count);
    BK_ASSERT(winner < loser);
    const bk_selection kept = bk_cursor_selection(&cursors->cursors[winner]);
    const bk_selection lost = bk_cursor_selection(&cursors->cursors[loser]);
    const bool is_same = bk_spot_is_same(kept.anchor, lost.anchor) &&
                         bk_spot_is_same(kept.place, lost.place);
    if (!is_same) {
        const bk_spot first_kept = bk_selection_first(&kept);
        const bk_spot first_lost = bk_selection_first(&lost);
        const bk_spot last_kept = bk_selection_last(&kept);
        const bk_spot last_lost = bk_selection_last(&lost);
        const bk_spot first = bk_spot_compare(first_lost, first_kept) < 0 ? first_lost : first_kept;
        const bk_spot last = bk_spot_compare(last_lost, last_kept) > 0 ? last_lost : last_kept;
        bool is_forward = cursors_is_forward(&kept);
        if (loser == cursors->last_added) {
            is_forward = cursors_is_forward(&lost);
            cursors->last_added = winner;
        }
        const bk_selection joined = is_forward ? (bk_selection){.anchor = first, .place = last}
                                               : (bk_selection){.anchor = last, .place = first};
        cursors->cursors[winner] = bk_cursor_of(joined);
    } else if (loser == cursors->last_added) {
        uint32_t before = loser - 1U;
        while (cursors->is_gone[before] != 0) before -= 1U;
        cursors->last_added = before;
    }
    cursors->is_gone[loser] = 1;
}

static void cursors_compact(bk_cursors *cursors) {
    uint32_t kept = 0;
    uint32_t last_added = 0;
    BK_ASSERT(cursors->is_gone[cursors->last_added] == 0);
    for (uint32_t index = 0; index < cursors->count; index += 1) {
        if (cursors->is_gone[index] != 0) continue;
        if (index == cursors->last_added) last_added = kept;
        cursors->cursors[kept] = cursors->cursors[index];
        kept += 1;
    }
    BK_ASSERT(kept > 0);
    cursors->count = kept;
    cursors->last_added = last_added;
}

void bk_cursors_join(bk_cursors *cursors) {
    BK_ASSERT(cursors->count > 0);
    BK_ASSERT(cursors->last_added < cursors->count);
    if (cursors->count == 1) return;
    cursors_sort(cursors);
    for (uint32_t index = 0; index < cursors->count; index += 1) cursors->is_gone[index] = 0;
    uint32_t now = cursors->order[0];
    for (uint32_t index = 1; index < cursors->count; index += 1) {
        const uint32_t next = cursors->order[index];
        const bk_selection first = bk_cursor_selection(&cursors->cursors[now]);
        const bk_selection second = bk_cursor_selection(&cursors->cursors[next]);
        if (!cursors_overlap(&first, &second)) {
            now = next;
            continue;
        }
        const uint32_t winner = now < next ? now : next;
        cursors_join_two(cursors, winner, now < next ? next : now);
        now = winner;
    }
    cursors_compact(cursors);
}

uint64_t bk_cursors_hash(const bk_cursors *cursors, const bk_reader *in_units) {
    BK_ASSERT(cursors->count > 0);
    BK_ASSERT(cursors->cursors != NULL);
    uint64_t hash = cursors->count;
    for (uint32_t index = 0; index < cursors->count; index += 1) {
        bk_selection one = bk_cursor_selection(&cursors->cursors[index]);
        if (in_units != NULL) {
            one.anchor = bk_spot_in_units(in_units, one.anchor);
            one.place = bk_spot_in_units(in_units, one.place);
        }
        hash = bk_spot_hash(bk_spot_hash(hash, one.anchor), one.place);
    }
    return hash;
}

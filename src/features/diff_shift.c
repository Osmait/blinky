#include "features/diff_shift.h"

#include "base/assert.h"
#include "features/diff_side.h"

#include <stdbool.h>
#include <stddef.h>
#include <stdint.h>

#define SHIFT_MAX 100U // How far a change may go to find a better place.

static bool shift_is_free(const bk_diff_pair *pair) {
    BK_ASSERT(pair->of[0].start <= pair->of[0].end);
    BK_ASSERT(pair->of[1].start <= pair->of[1].end);
    return bk_diff_range_is_empty(pair->of[0]) || bk_diff_range_is_empty(pair->of[1]);
}

// Each change goes to the left as far as it can, and if it gets to the one before, both are one.
static void shift_left(const bk_diff_side *sides, bk_diff_list *list) {
    uint32_t kept = 1;
    BK_ASSERT(list->count > 0);
    for (uint32_t at = 1; at < list->count; at += 1) {
        bk_diff_pair pair = list->items[at];
        bk_diff_pair *last = &list->items[kept - 1U];
        BK_ASSERT(pair.of[0].start >= last->of[0].end);
        const uint32_t length = pair.of[0].start - last->of[0].end;
        uint32_t moved = 0;
        while (moved < length && shift_is_free(&pair)) {
            bool is_same = true;
            for (uint32_t side = 0; side < BK_DIFF_SIDES; side += 1) {
                const uint32_t start = pair.of[side].start - 1U - moved;
                const uint32_t end = pair.of[side].end - 1U - moved;
                if (!bk_diff_is_same(&sides[side], start, &sides[side], end)) is_same = false;
            }
            if (!is_same) break;
            moved += 1;
        }
        pair = bk_diff_pair_move(&pair, -(int32_t)moved);
        if (moved == length && shift_is_free(&pair)) {
            last->of[0].end = pair.of[0].end;
            last->of[1].end = pair.of[1].end;
        } else {
            list->items[kept] = pair;
            kept += 1;
        }
    }
    list->count = kept;
}

// The same to the right. Here lines have to be equal with all their blanks.
static void shift_right(const bk_diff_side *sides, bk_diff_list *list) {
    uint32_t kept = 0;
    BK_ASSERT(list->count > 0);
    for (uint32_t at = 0; at + 1U < list->count; at += 1) {
        bk_diff_pair pair = list->items[at];
        bk_diff_pair *next = &list->items[at + 1U];
        BK_ASSERT(pair.of[0].end <= next->of[0].start);
        const uint32_t length = next->of[0].start - pair.of[0].end;
        uint32_t moved = 0;
        while (moved < length && shift_is_free(&pair)) {
            bool is_same = true;
            for (uint32_t side = 0; side < BK_DIFF_SIDES; side += 1) {
                const uint32_t start = pair.of[side].start + moved;
                const uint32_t end = pair.of[side].end + moved;
                if (start == end) continue;
                if (!bk_diff_side_is_equal(&sides[side], start, end)) is_same = false;
            }
            if (!is_same) break;
            moved += 1;
        }
        pair = bk_diff_pair_move(&pair, (int32_t)moved);
        if (moved == length && shift_is_free(&pair)) {
            next->of[0].start = pair.of[0].start;
            next->of[1].start = pair.of[1].start;
        } else {
            list->items[kept] = pair;
            kept += 1;
        }
    }
    list->items[kept] = list->items[list->count - 1U];
    list->count = kept + 1U;
    BK_ASSERT(list->count <= list->max);
}

// Where a change that has nothing in the side `empty` is best, without touching the others.
static int32_t shift_best(
    const bk_diff_side *sides, const bk_diff_pair *pair, uint32_t empty, const bk_diff_pair *room) {
    const uint32_t full = 1U - empty;
    const bk_diff_range none = pair->of[empty];
    const bk_diff_range some = pair->of[full];
    const bk_diff_side *side = &sides[full];
    BK_ASSERT(bk_diff_range_is_empty(none));
    BK_ASSERT(room->of[empty].start <= none.start);
    uint32_t before = 0;
    while (before + 1U < SHIFT_MAX && none.start > room->of[empty].start + before &&
           some.start > room->of[full].start + before &&
           bk_diff_side_is_equal(side, some.start - 1U - before, some.end - 1U - before)) {
        before += 1;
    }
    uint32_t after = 0;
    while (after < SHIFT_MAX && none.start + after < room->of[empty].end &&
           some.end + after < room->of[full].end &&
           bk_diff_side_is_equal(side, some.start + after, some.end + after)) {
        after += 1;
    }
    if (before == 0 && after == 0) return 0;
    int32_t best = 0;
    int64_t best_score = -1;
    for (int32_t moved = -(int32_t)before; moved <= (int32_t)after; moved += 1) {
        const bk_diff_range there = bk_diff_range_move(some, moved);
        const int64_t score = bk_diff_side_score(
                                  &sides[empty], bk_diff_range_move(none, moved).start) +
                              bk_diff_side_score(side, there.start) +
                              bk_diff_side_score(side, there.end);
        if (score <= best_score) continue;
        best_score = score;
        best = moved;
    }
    return best;
}

static void shift_to_best(const bk_diff_side *sides, bk_diff_list *list) {
    BK_ASSERT(list->count > 0);
    for (uint32_t at = 0; at < list->count; at += 1) {
        bk_diff_pair *pair = &list->items[at];
        if (!shift_is_free(pair)) continue;
        bk_diff_pair room = bk_diff_pair_whole(sides);
        for (uint32_t side = 0; side < BK_DIFF_SIDES; side += 1) {
            if (at > 0) room.of[side].start = list->items[at - 1U].of[side].end + 1U;
            if (at + 1U < list->count) room.of[side].end = list->items[at + 1U].of[side].start - 1U;
            BK_ASSERT(room.of[side].start <= room.of[side].end);
        }
        const uint32_t empty = bk_diff_range_is_empty(pair->of[0]) ? 0U : 1U;
        *pair = bk_diff_pair_move(pair, shift_best(sides, pair, empty, &room));
    }
}

void bk_diff_shift(const bk_diff_side *sides, bk_diff_list *list) {
    BK_ASSERT(list->count <= list->max);
    BK_ASSERT((sides[0].lines == NULL) == (sides[1].lines == NULL));
    if (list->count == 0) return;
    // The second time finds some that the first one brought together.
    shift_left(sides, list);
    shift_right(sides, list);
    shift_left(sides, list);
    shift_right(sides, list);
    shift_to_best(sides, list);
}

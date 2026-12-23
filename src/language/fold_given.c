#include "language/fold_given.h"

#include "base/assert.h"
#include "base/sort.h"
#include "language/fold_ranges.h"

#include <stdbool.h>
#include <stddef.h>
#include <stdint.h>

static bool given_is_after(const void *context, uint32_t a, uint32_t b) {
    const bk_fold_given *ranges = context;
    BK_ASSERT(ranges != NULL);
    BK_ASSERT(a != b || ranges[a].reserved == ranges[b].reserved);
    if (ranges[a].start_line != ranges[b].start_line) {
        return ranges[a].start_line > ranges[b].start_line;
    }
    return ranges[a].reserved > ranges[b].reserved;
}

static void given_swap(void *context, uint32_t a, uint32_t b) {
    bk_fold_given *ranges = context;
    BK_ASSERT(ranges != NULL);
    BK_ASSERT(a != b);
    const bk_fold_given kept = ranges[a];
    ranges[a] = ranges[b];
    ranges[b] = kept;
}

// The good ones, in order.
static uint32_t given_sort(bk_fold_given *ranges, uint32_t count, uint32_t lines) {
    uint32_t good = 0;
    bool is_sorted = true;
    for (uint32_t at = 0; at < count; at += 1) {
        const bk_fold_given range = ranges[at];
        if (range.end_line <= range.start_line || range.end_line >= lines) continue;
        ranges[good] = range;
        ranges[good].reserved = good;
        if (good > 0 && ranges[good - 1U].start_line > range.start_line) is_sorted = false;
        good += 1;
    }
    BK_ASSERT(good <= count);
    const bk_sort_by by = {.is_after = given_is_after, .swap = given_swap, .context = ranges};
    if (!is_sorted) bk_sort(&by, good);
    return good;
}

// Goes over them in order, and says how deep each one is.
typedef struct given_walk {
    bk_fold_given *ranges;
    uint32_t top; // The last one that may have the next one inside, or `BK_FOLD_NONE`.
    uint32_t level;
} given_walk;

// False if it is not one more: another one starts in the same line. `reserved` keeps what each one
// is inside of.
static bool given_enter(given_walk *walk, uint32_t at) {
    bk_fold_given *ranges = walk->ranges;
    bk_fold_given *range = &ranges[at];
    if (walk->top == BK_FOLD_NONE) {
        BK_ASSERT(walk->level == 0);
        range->reserved = BK_FOLD_NONE;
        walk->top = at;
        return true;
    }
    BK_ASSERT(walk->top < at);
    const bk_fold_given *top = &ranges[walk->top];
    if (range->start_line <= top->start_line) return false;
    if (range->end_line <= top->end_line) {
        range->reserved = walk->top;
        walk->top = at;
        walk->level += 1;
        return true;
    }
    // One that starts inside of another and ends after it is as deep as that one.
    if (range->start_line <= top->end_line) return true;
    uint32_t around = walk->top;
    while (around != BK_FOLD_NONE && ranges[around].end_line < range->start_line) {
        around = ranges[around].reserved;
        if (around != BK_FOLD_NONE) walk->level -= 1;
    }
    if (around != BK_FOLD_NONE) walk->level += 1;
    range->reserved = around;
    walk->top = at;
    return true;
}

uint32_t bk_fold_given_take(
    bk_fold_given *ranges, uint32_t count, uint32_t lines, uint32_t limit, bk_fold_list *list) {
    BK_ASSERT(limit > 0);
    BK_ASSERT(limit <= list->count_max);
    const uint32_t good = given_sort(ranges, count, lines);
    uint32_t counts[BK_FOLD_LEVELS_COUNTED] = {0};
    uint32_t found = 0;
    given_walk walk = {.ranges = ranges, .top = BK_FOLD_NONE};
    for (uint32_t at = 0; at < good; at += 1) {
        if (!given_enter(&walk, at)) continue;
        found += 1;
        if (walk.level < BK_FOLD_LEVELS_COUNTED) counts[walk.level] += 1;
    }
    BK_ASSERT(found <= good);
    bk_fold_share share = {.level = UINT32_MAX};
    if (found > limit) share = bk_fold_share_of(counts, BK_FOLD_LEVELS_COUNTED, limit);
    list->count = 0;
    walk = (given_walk){.ranges = ranges, .top = BK_FOLD_NONE};
    for (uint32_t at = 0; at < good; at += 1) {
        if (!given_enter(&walk, at)) continue;
        const bool is_last = walk.level == share.level && share.of_level > 0;
        if (walk.level >= share.level && !is_last) continue;
        if (is_last) share.of_level -= 1;
        const bk_fold_range fold = {.start_line = ranges[at].start_line,
            .end_line = ranges[at].end_line,
            .kind = ranges[at].kind};
        bk_fold_list_add(list, &fold);
    }
    BK_ASSERT(list->count <= limit);
    return found;
}

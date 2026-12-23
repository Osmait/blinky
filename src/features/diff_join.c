#include "features/diff_join.h"

#include "base/assert.h"
#include "features/diff_side.h"
#include "features/diff_slice.h"

#include <stdbool.h>
#include <stddef.h>
#include <stdint.h>

// Each operation rounds once, as in Monaco. `CMakeLists.txt` asks the same of the other compilers.
#if defined(__clang__)
#pragma STDC FP_CONTRACT OFF
#endif

#define JOIN_ROUNDS_MAX 11U
#define JOIN_MARKS_MAX 4U
#define JOIN_LINES_MIN 5U // Of one of the two changes, in both sides. It needs more.
#define JOIN_NEAR 2U
#define JOIN_GAP_LINES_MAX 5U
#define JOIN_GAP_UNITS_MAX 500U
#define JOIN_TEXT_UNITS_MAX 20U
#define JOIN_LINE_UNITS 40U
#define JOIN_SIZE_MAX ((2U * JOIN_LINE_UNITS) + 50U)
#define JOIN_EDGE_UNITS_MAX 3U
#define JOIN_EDGE_CHANGE_MIN 100U // It needs more.

static uint64_t join_items(const bk_diff_pair *pair) {
    BK_ASSERT(pair->of[0].start <= pair->of[0].end);
    BK_ASSERT(pair->of[1].start <= pair->of[1].end);
    return (uint64_t)bk_diff_range_count(pair->of[0]) + bk_diff_range_count(pair->of[1]);
}

// Lines
// ---------------------------------------------------------------------------------------------

static bool join_wants_lines(
    const bk_diff_side *side, const bk_diff_pair *before, const bk_diff_pair *after) {
    BK_ASSERT(side->lines != NULL);
    BK_ASSERT(after->of[0].start <= side->count);
    if (join_items(before) <= JOIN_LINES_MIN && join_items(after) <= JOIN_LINES_MIN) return false;
    uint32_t marks = 0;
    for (uint32_t line = before->of[0].end; line < after->of[0].start; line += 1) {
        marks += side->lines[line].marks;
        if (marks > JOIN_MARKS_MAX) return false;
    }
    return true;
}

void bk_diff_join_lines(const bk_diff_side *sides, bk_diff_list *list) {
    bool goes_on = list->count > 1U;
    BK_ASSERT(list->count <= list->max);
    BK_ASSERT(sides[0].lines != NULL);
    for (uint32_t round = 0; round < JOIN_ROUNDS_MAX && goes_on; round += 1) {
        uint32_t kept = 1;
        goes_on = false;
        for (uint32_t at = 1; at < list->count; at += 1) {
            bk_diff_pair *last = &list->items[kept - 1U];
            const bk_diff_pair pair = list->items[at];
            if (join_wants_lines(&sides[0], last, &pair)) {
                *last = bk_diff_pair_join(last, &pair);
                goes_on = true;
            } else {
                list->items[kept] = pair;
                kept += 1;
            }
        }
        list->count = kept;
    }
}

// Letters
// -------------------------------------------------------------------------------------------

void bk_diff_join_near(bk_diff_list *list) {
    uint32_t kept = list->count > 0 ? 1U : 0U;
    BK_ASSERT(list->count <= list->max);
    for (uint32_t at = 1; at < list->count; at += 1) {
        bk_diff_pair *last = &list->items[kept - 1U];
        const bk_diff_pair pair = list->items[at];
        const bool is_near = pair.of[0].start <= last->of[0].end + JOIN_NEAR ||
                             pair.of[1].start <= last->of[1].end + JOIN_NEAR;
        if (is_near) {
            *last = bk_diff_pair_join(last, &pair);
        } else {
            list->items[kept] = pair;
            kept += 1;
        }
    }
    list->count = kept;
    BK_ASSERT(list->count <= list->max);
}

// A range without the blanks at its ends.
static bk_diff_range join_trim(const uint16_t *letters, bk_diff_range range) {
    BK_ASSERT(letters != NULL);
    BK_ASSERT(range.start <= range.end);
    bk_diff_range text = range;
    while (text.start < text.end && bk_diff_letter_is_blank(letters[text.start])) text.start += 1;
    while (text.end > text.start && bk_diff_letter_is_blank(letters[text.end - 1U])) text.end -= 1;
    return text;
}

// How many line breaks there are in a range.
static uint32_t join_breaks(const bk_diff_slice *slice, bk_diff_range range) {
    BK_ASSERT(range.start <= range.end);
    BK_ASSERT(range.end <= slice->count);
    return bk_diff_slice_line(slice, range.end) - bk_diff_slice_line(slice, range.start);
}

// With Newton. The answer is good to the last bits, and `is_long` has room for a million times
// more: no two sizes are closer to its limit than two parts in a thousand million.
static double join_root(double number) {
    BK_ASSERT(number >= 0);
    BK_ASSERT(number < 1.0e6);
    if (number <= 0) return 0;
    double root = number > 1.0 ? number : 1.0;
    for (uint32_t step = 0; step < 20U; step += 1) root = 0.5 * (root + (number / root));
    return root;
}

static double join_power(double number) {
    BK_ASSERT(number >= 0);
    const double root = join_root(number);
    BK_ASSERT(root >= 0);
    return number * root;
}

bool bk_diff_join_is_long(const uint64_t *before, const uint64_t *after) {
    BK_ASSERT(before != NULL);
    BK_ASSERT(after != NULL);
    const uint64_t *changes[2] = {before, after};
    double sum = 0;
    for (uint32_t change = 0; change < 2U; change += 1) {
        double part = 0;
        for (uint32_t side = 0; side < BK_DIFF_SIDES; side += 1) {
            const uint64_t size = changes[change][side];
            part += join_power((double)(size < JOIN_SIZE_MAX ? size : JOIN_SIZE_MAX));
        }
        sum += join_power(part);
    }
    return sum > join_power(join_power((double)JOIN_SIZE_MAX)) * 1.3;
}

static bool join_wants_long(
    const bk_diff_slice *slices, const bk_diff_pair *before, const bk_diff_pair *after) {
    const bk_diff_range gap = {.start = before->of[0].end, .end = after->of[0].start};
    BK_ASSERT(gap.start <= gap.end);
    BK_ASSERT(gap.end <= slices[0].count);
    if (bk_diff_range_count(gap) > JOIN_GAP_UNITS_MAX) return false;
    if (join_breaks(&slices[0], gap) > JOIN_GAP_LINES_MAX) return false;
    const bk_diff_range text = join_trim(slices[0].letters, gap);
    if (bk_diff_range_count(text) > JOIN_TEXT_UNITS_MAX) return false;
    if (join_breaks(&slices[0], text) > 0) return false;
    uint64_t sizes[2][BK_DIFF_SIDES];
    for (uint32_t side = 0; side < BK_DIFF_SIDES; side += 1) {
        const bk_diff_range first = before->of[side];
        const bk_diff_range second = after->of[side];
        sizes[0][side] = ((uint64_t)join_breaks(&slices[side], first) * JOIN_LINE_UNITS) +
                         bk_diff_range_count(first);
        sizes[1][side] = ((uint64_t)join_breaks(&slices[side], second) * JOIN_LINE_UNITS) +
                         bk_diff_range_count(second);
    }
    return bk_diff_join_is_long(sizes[0], sizes[1]);
}

// How many letters at the edge of a line go with a change that has `items`: all or nothing.
static uint32_t join_edge(const bk_diff_slice *slice, bk_diff_range edge, uint64_t items) {
    BK_ASSERT(edge.start <= edge.end);
    BK_ASSERT(edge.end <= slice->count);
    if (items <= JOIN_EDGE_CHANGE_MIN) return 0;
    const bk_diff_range text = join_trim(slice->letters, edge);
    return bk_diff_range_count(text) <= JOIN_EDGE_UNITS_MAX ? bk_diff_range_count(edge) : 0;
}

// Up to where a change can grow without going into the ones at its sides.
static bk_diff_pair join_grow(const bk_diff_slice *slices, const bk_diff_pair *pair,
    const bk_diff_pair *before, const bk_diff_pair *after) {
    const bk_diff_slice *slice = &slices[0];
    const uint64_t items = join_items(pair);
    const bk_diff_range prefix = {
        .start = bk_diff_slice_line_start(slice, pair->of[0].start), .end = pair->of[0].start};
    const bk_diff_range suffix = {
        .start = pair->of[0].end, .end = bk_diff_slice_line_after(slice, pair->of[0].end)};
    const uint32_t left = join_edge(slice, prefix, items);
    const uint32_t right = join_edge(slice, suffix, items);
    bk_diff_pair grown = *pair;
    for (uint32_t side = 0; side < BK_DIFF_SIDES; side += 1) {
        const uint32_t start = before != NULL ? before->of[side].end : 0;
        const uint32_t end = after != NULL ? after->of[side].start : slices[side].count;
        const bk_diff_range range = pair->of[side];
        BK_ASSERT(start <= range.start);
        BK_ASSERT(range.end <= end);
        grown.of[side].start = range.start - start > left ? range.start - left : start;
        grown.of[side].end = end - range.end > right ? range.end + right : end;
    }
    return grown;
}

static void join_edges(const bk_diff_slice *slices, bk_diff_list *list) {
    uint32_t kept = 0;
    bk_diff_pair before = {0};
    BK_ASSERT(list->count > 0);
    BK_ASSERT(list->count <= list->max);
    for (uint32_t at = 0; at < list->count; at += 1) {
        const bk_diff_pair pair = list->items[at];
        const bk_diff_pair *after = at + 1U < list->count ? &list->items[at + 1U] : NULL;
        const bk_diff_pair grown = join_grow(slices, &pair, at > 0 ? &before : NULL, after);
        bk_diff_pair *last = kept > 0 ? &list->items[kept - 1U] : NULL;
        const bool touches = last != NULL && last->of[0].end == grown.of[0].start &&
                             last->of[1].end == grown.of[1].start;
        if (touches) {
            *last = bk_diff_pair_join(last, &grown);
        } else {
            list->items[kept] = grown;
            kept += 1;
        }
        before = pair;
    }
    list->count = kept;
}

void bk_diff_join_long(const bk_diff_slice *slices, bk_diff_list *list) {
    bool goes_on = true;
    BK_ASSERT(list->count <= list->max);
    BK_ASSERT(slices[0].is_trimmed == slices[1].is_trimmed);
    if (list->count == 0) return;
    for (uint32_t round = 0; round < JOIN_ROUNDS_MAX && goes_on; round += 1) {
        uint32_t kept = 1;
        goes_on = false;
        for (uint32_t at = 1; at < list->count; at += 1) {
            bk_diff_pair *last = &list->items[kept - 1U];
            const bk_diff_pair pair = list->items[at];
            if (join_wants_long(slices, last, &pair)) {
                *last = bk_diff_pair_join(last, &pair);
                goes_on = true;
            } else {
                list->items[kept] = pair;
                kept += 1;
            }
        }
        list->count = kept;
    }
    join_edges(slices, list);
}

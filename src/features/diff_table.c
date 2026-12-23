#include "features/diff_table.h"

#include "base/arena.h"
#include "base/assert.h"
#include "base/memory.h"
#include "features/diff_side.h"

#include <stdalign.h>
#include <stdbool.h>
#include <stddef.h>
#include <stdint.h>

// The scores are added in another order for each way to a cell, so two that should be equal may not
// be, and that decides. To choose as Monaco, each sum has to round as in JavaScript: 64 bits, once.
#if defined(__FAST_MATH__)
#error "this file cannot be compiled with -ffast-math"
#endif
#if defined(__FLT_EVAL_METHOD__)
_Static_assert(__FLT_EVAL_METHOD__ == 0, "this file needs -msse2 -mfpmath=sse in x86 of 32 bits");
#endif

// `CMakeLists.txt` asks the same of the other compilers.
#if defined(__clang__)
#pragma STDC FP_CONTRACT OFF
#endif

#define TABLE_SIDE_MAX (BK_DIFF_TABLE_LINES - 2U) // The other one has an item at least.
#define TABLE_CELLS_MAX ((BK_DIFF_TABLE_LINES / 2U) * (BK_DIFF_TABLE_LINES / 2U))

// How the best way gets to a cell.
#define WAY_FIRST 1U  // Without this item of the first side.
#define WAY_SECOND 2U // Without this one of the second side.
#define WAY_BOTH 3U   // The two are the same.

bk_diff_table bk_diff_table_create(bk_arena *arena) {
    const uint64_t items = TABLE_SIDE_MAX;
    BK_ASSERT(arena != NULL);
    const bk_diff_table table = {
        .scores = bk_arena_take(arena, items * sizeof(double), alignof(double)),
        .bonus = bk_arena_take(arena, items * sizeof(double), alignof(double)),
        .runs = bk_arena_take(arena, items * sizeof(uint32_t), alignof(uint32_t)),
        .ways = bk_arena_take(arena, (TABLE_CELLS_MAX / 4U) + 1U, 1),
    };
    BK_ASSERT(bk_arena_is_measuring(arena) == (table.ways == NULL));
    return table;
}

bool bk_diff_table_fits(const bk_diff_side *sides) {
    const uint64_t items = (uint64_t)sides[0].count + sides[1].count;
    BK_ASSERT((sides[0].letters == NULL) == (sides[1].letters == NULL));
    BK_ASSERT((sides[0].letters == NULL) != (sides[0].lines == NULL));
    return items < (sides[0].letters != NULL ? BK_DIFF_TABLE_LETTERS : BK_DIFF_TABLE_LINES);
}

// Worth
// ---------------------------------------------------------------------------------------------

typedef union table_bits {
    double number;
    uint64_t bits;
} table_bits;

// The natural logarithm, with the same operations as `log` of FDLIBM, which is what V8 has, so that
// the last bit is the same too. `THIRD_PARTY_NOTICES.md` has its license.
//
// Copyright (C) 1993 by Sun Microsystems, Inc. All rights reserved.
// Developed at SunSoft, a Sun Microsystems, Inc. business. Permission to use, copy, modify, and
// distribute this software is freely granted, provided that this notice is preserved.
static double table_logarithm(uint32_t number) {
    static const double high = 6.93147180369123816490e-01;
    static const double low = 1.90821492927058770002e-10;
    BK_ASSERT(number > 0);
    if (number == 1U) return 0;
    // `number` is 2 to the `power` times a number close to 1, and `rest` is what that one has over.
    table_bits split = {.number = (double)number};
    const uint32_t word = (uint32_t)(split.bits >> 32U);
    const uint32_t fraction = word & 0xFFFFFU;
    const uint32_t half = (fraction + 0x95F64U) & 0x100000U;
    const uint32_t exponent = (word >> 20U) + (half >> 20U);
    BK_ASSERT(exponent >= 1023U);
    const double power = (double)(exponent - 1023U);
    split.bits = (split.bits & 0xFFFFFFFFU) | ((uint64_t)(fraction | (half ^ 0x3FF00000U)) << 32U);
    const double rest = split.number - 1.0;
    if ((0xFFFFFU & (2U + fraction)) < 3U) {
        // Almost a power of two. For a whole number of 32 bits, `rest` may only be zero or very
        // small.
        const double tail = rest * rest * (0.5 - (0.33333333333333333 * rest));
        return (power * high) - ((tail - (power * low)) - rest);
    }
    const double ratio = rest / (2.0 + rest);
    const double z = ratio * ratio;
    const double w = z * z;
    const double even = w * (3.999999999940941908e-01 +
                                w * (2.222219843214978396e-01 + w * 1.531383769920937332e-01));
    const double odd = z *
                       (6.666666666666735130e-01 +
                           w * (2.857142874366239149e-01 +
                                   w * (1.818357216161805012e-01 + w * 1.479819860511658591e-01)));
    const double both = odd + even;
    if (fraction > 0x6147AU && fraction < 0x6B851U) {
        const double square = 0.5 * rest * rest;
        return (power * high) - ((square - (ratio * (square + both) + power * low)) - rest);
    }
    return (power * high) - ((ratio * (rest - both) - power * low) - rest);
}

double bk_diff_table_worth(uint32_t units) {
    BK_ASSERT(units < UINT32_MAX);
    if (units == 0) return 0.1;
    const double worth = 1.0 + table_logarithm(1U + units);
    BK_ASSERT(worth > 1.0);
    return worth;
}

// Cells
// ---------------------------------------------------------------------------------------------

static uint32_t table_way(const bk_diff_table *table, uint32_t cell) {
    const uint32_t way = ((uint32_t)table->ways[cell / 4U] >> (2U * (cell % 4U))) & 3U;
    BK_ASSERT(cell < TABLE_CELLS_MAX);
    BK_ASSERT(way > 0);
    return way;
}

static void table_way_set(const bk_diff_table *table, uint32_t cell, uint32_t way) {
    const uint32_t shift = 2U * (cell % 4U);
    BK_ASSERT(cell < TABLE_CELLS_MAX);
    BK_ASSERT(way <= WAY_BOTH);
    // The cells come in order, so the first one of a byte cleans the others.
    if (shift == 0) table->ways[cell / 4U] = 0;
    table->ways[cell / 4U] |= (uint8_t)(way << shift);
}

bk_diff_answer bk_diff_table_open(
    bk_diff_table *table, const bk_diff_side *sides, bk_diff_steps *steps) {
    const bk_diff_side *second = &sides[1];
    BK_ASSERT(bk_diff_table_fits(sides));
    BK_ASSERT(sides[0].count > 0);
    BK_ASSERT(second->count > 0);
    table->row = 0;
    if (!bk_diff_steps_take(steps, (uint64_t)sides[0].count * second->count)) return BK_DIFF_LATE;
    for (uint32_t at = 0; at < second->count; at += 1) {
        table->scores[at] = 0;
        table->runs[at] = 0;
        table->bonus[at] = second->letters != NULL ? 1.0
                                                   : bk_diff_table_worth(second->lines[at].units);
    }
    return BK_DIFF_MORE;
}

static void table_row(bk_diff_table *table, const bk_diff_side *sides) {
    const bk_diff_side *second = &sides[1];
    const uint32_t row = table->row;
    // What was in the last row, one place to the left.
    double corner = 0;
    uint32_t corner_run = 0;
    double left = 0;
    BK_ASSERT(row < sides[0].count);
    BK_ASSERT(second->count <= TABLE_SIDE_MAX);
    for (uint32_t at = 0; at < second->count; at += 1) {
        const double above = table->scores[at];
        const uint32_t above_run = table->runs[at];
        const double best = above > left ? above : left;
        double score = -1;
        if (bk_diff_is_same(&sides[0], row, second, at)) {
            const bool is_whole = second->letters != NULL ||
                                  sides[0].lines[row].whole == second->lines[at].whole;
            score = corner + (double)corner_run;
            score += is_whole ? table->bonus[at] : 0.99;
        }
        const bool is_both = score >= best;
        const uint32_t way = is_both ? WAY_BOTH : above >= left ? WAY_FIRST : WAY_SECOND;
        table_way_set(table, (row * second->count) + at, way);
        table->scores[at] = is_both ? score : best;
        table->runs[at] = is_both ? corner_run + 1U : 0;
        corner = above;
        corner_run = above_run;
        left = table->scores[at];
    }
}

// The changes are what is between the items that go together, from the end to the start.
static bool table_collect(
    const bk_diff_table *table, const bk_diff_side *sides, bk_diff_list *found) {
    bk_diff_pair gap = bk_diff_pair_whole(sides);
    const uint32_t steps_max = sides[0].count + sides[1].count;
    uint32_t first = sides[0].count;
    uint32_t second = sides[1].count;
    found->count = 0;
    for (uint32_t step = 0; step < steps_max && first > 0 && second > 0; step += 1) {
        const uint32_t way = table_way(table, ((first - 1U) * sides[1].count) + second - 1U);
        if (way == WAY_BOTH) {
            gap.of[0].start = first;
            gap.of[1].start = second;
            const bool has_gap = !bk_diff_range_is_empty(gap.of[0]) ||
                                 !bk_diff_range_is_empty(gap.of[1]);
            if (has_gap && !bk_diff_list_add(found, &gap)) return false;
            gap.of[0].end = first - 1U;
            gap.of[1].end = second - 1U;
        }
        if (way != WAY_SECOND) first -= 1;
        if (way != WAY_FIRST) second -= 1;
    }
    BK_ASSERT(first == 0 || second == 0);
    gap.of[0].start = 0;
    gap.of[1].start = 0;
    const bool has_gap = !bk_diff_range_is_empty(gap.of[0]) || !bk_diff_range_is_empty(gap.of[1]);
    if (has_gap && !bk_diff_list_add(found, &gap)) return false;
    bk_diff_list_reverse(found);
    return true;
}

bk_diff_answer bk_diff_table_run(
    bk_diff_table *table, const bk_diff_side *sides, uint32_t *work, bk_diff_list *found) {
    BK_ASSERT(table->row <= sides[0].count);
    BK_ASSERT(sides[1].count > 0);
    while (table->row < sides[0].count) {
        if (*work == 0) return BK_DIFF_MORE;
        table_row(table, sides);
        table->row += 1;
        (void)bk_diff_work_take(work, sides[1].count);
    }
    return table_collect(table, sides, found) ? BK_DIFF_FOUND : BK_DIFF_FULL;
}

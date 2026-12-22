#include "view/heights.h"

#include "base/arena.h"
#include "base/result.h"
#include "test.h"
#include "text/marks.h"

#include <stdalign.h>
#include <stdint.h>

#define TALL_MAX 12U
#define ZONES_MAX 8U
#define ROWS_MAX 40U

static alignas(BK_ARENA_ALIGNMENT_BYTES_MAX) uint8_t memory_of_heights[16384];

static bk_heights heights_open(void) {
    bk_arena arena = bk_arena_open(memory_of_heights, sizeof(memory_of_heights));
    return bk_heights_create(&arena, ZONES_MAX, TALL_MAX);
}

// Each row has the highest of the ones that it is in.
static void tall_rows_are_as_in_an_array(void) {
    bk_heights heights = heights_open();
    for (uint32_t seed = 0; seed < 3000; seed += 1) {
        test_random random = {.state = seed};
        uint32_t rows[ROWS_MAX] = {0};
        bk_heights_line_start(&heights);
        const uint32_t count = test_random_next(&random) % (TALL_MAX + 1U);
        for (uint32_t index = 0; index < count; index += 1) {
            const uint32_t first = test_random_next(&random) % ROWS_MAX;
            const uint32_t last = first + (test_random_next(&random) % (ROWS_MAX - first));
            const uint32_t height = 1U + (test_random_next(&random) % 6U);
            for (uint32_t row = first; row <= last; row += 1) {
                if (rows[row] < height) rows[row] = height;
            }
            bk_heights_line_tall(
                &heights, &(bk_tall_rows){.first = first, .last = last, .height = height});
        }
        bk_heights_line_end(&heights);
        uint32_t tall = 0;
        uint64_t height = 0;
        for (uint32_t row = 0; row <= ROWS_MAX; row += 1) {
            const bk_tall_sum before = bk_heights_line_before(&heights, row);
            TEST_CHECK(before.rows == tall);
            TEST_CHECK(before.height == height);
            if (row == ROWS_MAX) break;
            tall += rows[row] > 0 ? 1U : 0U;
            height += rows[row];
        }
        for (uint32_t at = 1; at < heights.parts_count; at += 1) {
            const bk_tall_rows *left = &heights.line_parts[at - 1U];
            const bk_tall_rows *right = &heights.line_parts[at];
            TEST_CHECK(left->last < right->first);
            const uint32_t is_together = left->last + 1U == right->first ? 1U : 0U;
            TEST_CHECK(is_together == 0 || left->height != right->height);
        }
    }
}

static void zones_go_by_row_and_ordinal_and_turn(void) {
    bk_heights heights = heights_open();
    static const int32_t ordinals[] = {3, -2, 3, -2};
    static const uint32_t rows[] = {1, 1, 1, 0};
    static const uint32_t expected[] = {3, 1, 0, 2};
    bk_mark zones[4];
    bk_heights_line_start(&heights);
    for (uint32_t index = 0; index < 4; index += 1) {
        const bk_zone_options options = {.height = index, .ordinal = ordinals[index]};
        TEST_CHECK(bk_heights_zone_add(&heights, &options, &zones[index]) == BK_OK);
        bk_heights_line_zone(
            &heights, &(bk_line_zone){.index = zones[index].index, .row = rows[index]});
    }
    bk_heights_line_end(&heights);
    for (uint32_t at = 0; at < 4; at += 1) {
        TEST_CHECK(heights.line_zones[at].index == zones[expected[at]].index);
    }
}

static void a_part_of_a_row_is_rounded(void) {
    TEST_CHECK(bk_heights_of_parts(BK_ROW_PARTS, 19) == 19);
    TEST_CHECK(bk_heights_of_parts(BK_ROW_PARTS / 2U, 19) == 10);
    TEST_CHECK(bk_heights_of_parts(BK_ROW_PARTS / 4U, 19) == 5);
    TEST_CHECK(bk_heights_of_parts(0, 19) == 0);
    TEST_CHECK(bk_heights_of_parts(BK_ROW_PARTS_MAX, BK_HEIGHT_MAX) == BK_HEIGHT_MAX);
}

static void there_is_room_for_so_many(void) {
    bk_heights heights = heights_open();
    bk_mark added = {.index = 0};
    const bk_zone_options options = {.height = 1};
    for (uint32_t index = 0; index < ZONES_MAX; index += 1) {
        TEST_CHECK(bk_heights_zone_add(&heights, &options, &added) == BK_OK);
    }
    TEST_CHECK(bk_heights_zone_add(&heights, &options, &added) == BK_LIMIT_REACHED);
    bk_heights_zone_remove(&heights, (bk_mark){.index = added.index, .age = added.age});
    TEST_CHECK(bk_heights_zone_add(&heights, &options, &added) == BK_OK);
    const bk_mark_range range = {.start = 0, .end = 1};
    for (uint32_t index = 0; index < TALL_MAX; index += 1) {
        TEST_CHECK(bk_heights_tall_add(&heights, range, 1, &added) == BK_OK);
    }
    TEST_CHECK(bk_heights_tall_add(&heights, range, 1, &added) == BK_LIMIT_REACHED);
}

int main(void) {
    static const test_case cases[] = {
        TEST_CASE(tall_rows_are_as_in_an_array),
        TEST_CASE(zones_go_by_row_and_ordinal_and_turn),
        TEST_CASE(a_part_of_a_row_is_rounded),
        TEST_CASE(there_is_room_for_so_many),
    };
    return test_run(cases, sizeof(cases) / sizeof(cases[0]));
}

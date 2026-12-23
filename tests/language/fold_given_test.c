#include "language/fold_given.h"

#include "base/arena.h"
#include "language/fold_ranges.h"
#include "test.h"

#include <stdalign.h>
#include <stdint.h>

#define RANGES 64U

static alignas(BK_ARENA_ALIGNMENT_BYTES_MAX) uint8_t memory_of_ranges[4096];

static bk_fold_list list_open(void) {
    bk_arena arena = bk_arena_open(memory_of_ranges, sizeof(memory_of_ranges));
    return bk_fold_list_create(&arena, RANGES);
}

static void test_the_first_one_of_a_line_stays(void) {
    bk_fold_given ranges[] = {{.start_line = 5, .end_line = 9, .kind = 1},
        {.start_line = 2, .end_line = 3, .kind = 2}, {.start_line = 5, .end_line = 20, .kind = 3},
        {.start_line = 4, .end_line = 4, .kind = 4}, {.start_line = 0, .end_line = 30, .kind = 5},
        {.start_line = 1, .end_line = 29, .kind = 6}};
    bk_fold_list list = list_open();
    TEST_CHECK(bk_fold_given_take(ranges, 6, 30, RANGES, &list) == 3);
    TEST_CHECK(list.count == 3);
    TEST_CHECK(list.starts[0] == 1 && list.kinds[0] == 6);
    TEST_CHECK(list.starts[1] == 2 && list.kinds[1] == 2);
    TEST_CHECK(list.starts[2] == 5 && list.kinds[2] == 1);
}

static void test_the_deepest_ones_are_left_out(void) {
    bk_fold_given ranges[RANGES];
    // One inside of another, and two more apart from them.
    for (uint32_t at = 0; at < 40; at += 1) {
        ranges[at] = (bk_fold_given){.start_line = at, .end_line = 100U - at};
    }
    ranges[40] = (bk_fold_given){.start_line = 102, .end_line = 105};
    ranges[41] = (bk_fold_given){.start_line = 103, .end_line = 104};
    bk_fold_list list = list_open();
    TEST_CHECK(bk_fold_given_take(ranges, 42, 200, 5, &list) == 42);
    TEST_CHECK(list.count == 5);
    // Two of the first level, two of the second one, and the first one of the third.
    TEST_CHECK(list.starts[0] == 0 && list.starts[1] == 1 && list.starts[2] == 2);
    TEST_CHECK(list.starts[3] == 102 && list.starts[4] == 103);
    // Monaco counts 30 levels, so there are less than the limit.
    TEST_CHECK(bk_fold_given_take(ranges, 42, 200, 41, &list) == 42);
    TEST_CHECK(list.count == 33);
}

int main(void) {
    static const test_case cases[] = {
        TEST_CASE(test_the_first_one_of_a_line_stays),
        TEST_CASE(test_the_deepest_ones_are_left_out),
    };
    return test_run(cases, sizeof(cases) / sizeof(cases[0]));
}

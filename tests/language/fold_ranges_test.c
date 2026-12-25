#include "language/fold_ranges.h"

#include "base/arena.h"
#include "language/folds_model.h"
#include "test.h"

#include <stdalign.h>
#include <stdbool.h>
#include <stdint.h>

#define ACTIONS 4096U
#define SEEDS 300U

static alignas(BK_ARENA_ALIGNMENT_BYTES_MAX) uint8_t memory_of_ranges[4096];
static uint8_t actions[ACTIONS];

static void test_two_lists_are_one_as_monaco_writes(void) {
    test_random random = {.state = 21};
    for (uint32_t seed = 0; seed < SEEDS; seed += 1) {
        for (uint32_t at = 0; at < ACTIONS; at += 1) {
            actions[at] = (uint8_t)(test_random_next(&random) >> 8U);
        }
        folds_model_merge(actions, ACTIONS);
    }
}

static void test_what_has_no_room_is_counted(void) {
    bk_arena arena = bk_arena_open(memory_of_ranges, sizeof(memory_of_ranges));
    bk_fold_list found = bk_fold_list_create(&arena, 5);
    bk_fold_list kept = bk_fold_list_create(&arena, 5);
    bk_fold_list merged = bk_fold_list_create(&arena, 3);
    for (uint32_t at = 0; at < 5; at += 1) {
        const bk_fold_range fold = {.start_line = 10U * at, .end_line = (10U * at) + 5U};
        bk_fold_list_add(&found, &fold);
    }
    const bk_fold_merge merge = {.found = &found, .kept = &kept, .lines = 100};
    TEST_CHECK(bk_fold_list_merge(&merge, &merged) == 2);
    TEST_CHECK(merged.count == 3);
    TEST_CHECK(merged.starts[2] == 20);
    // Without a line where one ends, it is not one.
    const bk_fold_merge shorter = {.found = &found, .kept = &kept, .lines = 25};
    TEST_CHECK(bk_fold_list_merge(&shorter, &merged) == 0);
    TEST_CHECK(merged.count == 2);
}

// Only edits leave them so: `starts` and `ends` are of ranges made by hand.
static void made_by_hand(
    bk_fold_list *list, const uint32_t *starts, const uint32_t *ends, uint32_t count) {
    TEST_CHECK(count <= list->count_max);
    for (uint32_t at = 0; at < count; at += 1) {
        list->starts[at] = starts[at];
        list->ends[at] = ends[at];
        list->kinds[at] = 0;
        list->flags[at] = (uint8_t)(BK_FOLD_IS_MADE | (at % 2U == 0 ? BK_FOLD_IS_COLLAPSED : 0));
    }
    list->count = count;
}

// Monaco goes over them as they are, and loses each one that starts before the last one.
static void test_what_is_kept_may_come_in_any_order(void) {
    bk_arena arena = bk_arena_open(memory_of_ranges, sizeof(memory_of_ranges));
    bk_fold_list found = bk_fold_list_create(&arena, 5);
    bk_fold_list kept = bk_fold_list_create(&arena, 5);
    bk_fold_list merged = bk_fold_list_create(&arena, 10);
    const uint32_t starts[] = {40, 20, 5, 22};
    const uint32_t ends[] = {45, 30, 8, 25};
    made_by_hand(&kept, starts, ends, 4);
    // The first one is crossed by the one of 5 to 8, and what is made by hand wins.
    const bk_fold_range crossed = {.start_line = 4, .end_line = 6};
    const bk_fold_range good = {.start_line = 10, .end_line = 50};
    bk_fold_list_add(&found, &crossed);
    bk_fold_list_add(&found, &good);
    const bk_fold_merge merge = {.found = &found, .kept = &kept, .lines = 100};
    TEST_CHECK(bk_fold_list_merge(&merge, &merged) == 0);
    const uint32_t lines[] = {5, 10, 20, 22, 40};
    const bool are_collapsed[] = {true, false, false, false, true};
    TEST_CHECK(merged.count == 5);
    for (uint32_t at = 0; at < 5; at += 1) {
        const bk_fold_range fold = bk_fold_list_at(&merged, at);
        TEST_CHECK(fold.start_line == lines[at]);
        TEST_CHECK(fold.is_collapsed == are_collapsed[at]);
    }
    TEST_CHECK(merged.ends[2] == 30 && merged.ends[4] == 45);
}

static void test_the_limit_takes_the_ones_that_are_less_deep(void) {
    const uint32_t counts[] = {2, 0, 3, 4, 0};
    bk_fold_share share = bk_fold_share_of(counts, 5, 6);
    TEST_CHECK(share.level == 3 && share.of_level == 1);
    share = bk_fold_share_of(counts, 5, 5);
    TEST_CHECK(share.level == 3 && share.of_level == 0);
    share = bk_fold_share_of(counts, 5, 1);
    TEST_CHECK(share.level == 0 && share.of_level == 1);
    // All of them have room, and so has what is deeper than what is counted.
    share = bk_fold_share_of(counts, 5, 11);
    TEST_CHECK(share.level == 4 && share.of_level == 2);
}

int main(void) {
    static const test_case cases[] = {
        TEST_CASE(test_two_lists_are_one_as_monaco_writes),
        TEST_CASE(test_what_has_no_room_is_counted),
        TEST_CASE(test_what_is_kept_may_come_in_any_order),
        TEST_CASE(test_the_limit_takes_the_ones_that_are_less_deep),
    };
    return test_run(cases, sizeof(cases) / sizeof(cases[0]));
}

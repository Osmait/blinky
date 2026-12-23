#include "features/matches.h"

#include "base/arena.h"
#include "base/memory.h"
#include "features/matches_model.h"
#include "test.h"
#include "text/search.h"

#include <stdalign.h>
#include <stdint.h>

static bk_matches matches_open(void) {
    static alignas(BK_ARENA_ALIGNMENT_BYTES_MAX) uint8_t memory[4096];
    bk_memory_allow(memory, sizeof(memory));
    bk_arena arena = bk_arena_open(memory, sizeof(memory));
    return bk_matches_create(&arena, 4);
}

static void matches_put(bk_matches *self, uint32_t start, uint32_t end) {
    const bk_match match = {.start = {start}, .end = {end}};
    TEST_CHECK(bk_matches_add(self, &match));
}

static void the_old_ones_are_seen_until_the_end(void) {
    bk_matches self = matches_open();
    bk_matches_start(&self);
    matches_put(&self, 1, 2);
    TEST_CHECK(bk_matches_count(&self) == 0);
    bk_matches_show(&self);
    TEST_CHECK(bk_matches_count(&self) == 1);
    bk_matches_start(&self);
    matches_put(&self, 5, 6);
    matches_put(&self, 7, 9);
    TEST_CHECK(bk_matches_count(&self) == 1);
    TEST_CHECK(bk_matches_at(&self, 0).start.at == 1);
    bk_matches_show(&self);
    TEST_CHECK(bk_matches_count(&self) == 2);
    TEST_CHECK(bk_matches_at(&self, 1).end.at == 9);
}

static void after_the_last_one_comes_the_first(void) {
    bk_matches self = matches_open();
    TEST_CHECK(bk_matches_after(&self, (bk_match_place){0}) == BK_MATCHES_NONE);
    TEST_CHECK(bk_matches_before(&self, (bk_match_place){0}) == BK_MATCHES_NONE);
    bk_matches_start(&self);
    matches_put(&self, 2, 4);
    matches_put(&self, 6, 8);
    bk_matches_show(&self);
    TEST_CHECK(bk_matches_after(&self, (bk_match_place){.byte = 2}) == 0);
    TEST_CHECK(bk_matches_after(&self, (bk_match_place){.byte = 2, .is_past = true}) == 1);
    TEST_CHECK(bk_matches_after(&self, (bk_match_place){.byte = 7}) == 0);
    TEST_CHECK(bk_matches_before(&self, (bk_match_place){.byte = 7}) == 0);
    TEST_CHECK(bk_matches_before(&self, (bk_match_place){.byte = 3}) == 1);
}

static void it_answers_as_a_list(void) {
    test_random random = {.state = 20261223};
    uint8_t data[256];
    for (uint32_t run = 0; run < 400; run += 1) {
        for (uint32_t at = 0; at < sizeof(data); at += 1) {
            data[at] = (uint8_t)(test_random_next(&random) >> 8U);
        }
        matches_model_play(data, sizeof(data));
    }
}

int main(void) {
    static const test_case cases[] = {
        TEST_CASE(the_old_ones_are_seen_until_the_end),
        TEST_CASE(after_the_last_one_comes_the_first),
        TEST_CASE(it_answers_as_a_list),
    };
    return test_run(cases, sizeof(cases) / sizeof(cases[0]));
}

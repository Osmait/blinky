#include "base/stretches.h"

#include "base/arena.h"
#include "base/stretches_model.h"
#include "test.h"

#include <stdalign.h>
#include <stdint.h>

#define ACTION_COUNT 4096U
#define SEED_COUNT 64U
#define ROOM 4U

static bk_stretches open_empty(uint32_t total) {
    static alignas(BK_ARENA_ALIGNMENT_BYTES_MAX) uint8_t block[64];
    bk_arena arena = bk_arena_open(block, sizeof(block));
    bk_stretches stretches = bk_stretches_create(&arena, ROOM);
    bk_stretches_clear(&stretches, total);
    return stretches;
}

static void random_actions_equal_the_model(void) {
    static uint8_t actions[ACTION_COUNT];
    for (uint32_t seed = 0; seed < SEED_COUNT; seed += 1) {
        test_random random = {.state = seed};
        for (uint32_t index = 0; index < ACTION_COUNT; index += 1) {
            actions[index] = (uint8_t)test_random_next(&random);
        }
        stretches_model_run(actions, ACTION_COUNT);
    }
}

// The ones with the least between them become one first.
static void a_full_list_joins_the_nearest(void) {
    bk_stretches stretches = open_empty(300);
    static const bk_stretch all[ROOM] = {{0, 1}, {40, 41}, {43, 44}, {200, 201}};
    for (uint32_t index = 0; index < ROOM; index += 1) bk_stretches_add(&stretches, all[index]);
    TEST_CHECK(bk_stretches_is_full(&stretches));
    bk_stretches_squeeze(&stretches);
    TEST_CHECK(bk_stretches_count(&stretches) == 2U);
    TEST_CHECK(bk_stretches_has(&stretches, 42));
    TEST_CHECK(!bk_stretches_has(&stretches, 100));
}

static void add_over_another(void) {
    bk_stretches stretches = open_empty(100);
    bk_stretches_add(&stretches, (bk_stretch){.start = 10, .end = 20});
    bk_stretches_add(&stretches, (bk_stretch){.start = 19, .end = 30});
}

static void add_to_a_full_list(void) {
    bk_stretches stretches = open_empty(100);
    for (uint32_t index = 0; index <= ROOM; index += 1) {
        bk_stretches_add(&stretches, (bk_stretch){.start = index * 2U, .end = (index * 2U) + 1U});
    }
}

static void misuse_stops_the_program(void) {
    TEST_CHECK_ASSERTS(add_over_another, "<= added.start");
    TEST_CHECK_ASSERTS(add_to_a_full_list, "is_full");
}

int main(void) {
    static const test_case cases[] = {
        TEST_CASE(random_actions_equal_the_model),
        TEST_CASE(a_full_list_joins_the_nearest),
        TEST_CASE(misuse_stops_the_program),
    };
    return test_run(cases, sizeof(cases) / sizeof(cases[0]));
}

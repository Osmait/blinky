#include "base/pool.h"

#include "base/arena.h"
#include "base/pool_model.h"
#include "base/result.h"
#include "test.h"

#include <stdalign.h>
#include <stddef.h>
#include <stdint.h>

#define BLOCK_SIZE_BYTES 512U
#define ACTION_COUNT 4096U
#define SEED_COUNT 64U

static alignas(BLK_ARENA_ALIGNMENT_BYTES_MAX) uint8_t block[BLOCK_SIZE_BYTES];

static const blk_pool_options options = {
    .item_size_bytes = sizeof(uint32_t),
    .item_alignment_bytes = alignof(uint32_t),
    .count_max = 2,
};

static blk_pool pool_create(void) {
    blk_arena arena = blk_arena_open(block, BLOCK_SIZE_BYTES);
    blk_pool pool;
    blk_pool_init(&pool, &arena, &options);
    blk_arena_seal(&arena);
    return pool;
}

static void measuring_touches_nothing(void) {
    blk_arena arena = blk_arena_measure();
    blk_pool pool;
    blk_pool_init(&pool, &arena, &options);
    TEST_CHECK(pool.items == NULL);
    TEST_CHECK(arena.used_bytes >= 2 * (sizeof(uint32_t) + sizeof(uint32_t)));
}

static void random_actions_equal_the_model(void) {
    static uint8_t actions[ACTION_COUNT];
    for (uint32_t seed = 0; seed < SEED_COUNT; seed += 1) {
        test_random random = {.state = seed};
        for (uint32_t index = 0; index < ACTION_COUNT; index += 1) {
            actions[index] = (uint8_t)test_random_next(&random);
        }
        pool_model_run(actions, ACTION_COUNT);
    }
}

static void release_twice(void) {
    blk_pool pool = pool_create();
    uint32_t index = 0;
    TEST_CHECK(blk_pool_acquire(&pool, &index) == BLK_OK);
    blk_pool_release(&pool, index);
    blk_pool_release(&pool, index);
}

static void use_out_of_range(void) {
    const blk_pool pool = pool_create();
    (void)blk_pool_item(&pool, 2);
}

static void misuse_stops_the_program(void) {
    TEST_CHECK_ASSERTS(release_twice, "POOL_LINK_IN_USE");
    TEST_CHECK_ASSERTS(use_out_of_range, "index < pool->count_max");
}

int main(void) {
    static const test_case cases[] = {
        TEST_CASE(measuring_touches_nothing),
        TEST_CASE(random_actions_equal_the_model),
        TEST_CASE(misuse_stops_the_program),
    };
    return test_run(cases, sizeof(cases) / sizeof(cases[0]));
}

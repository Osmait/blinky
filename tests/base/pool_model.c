#include "base/pool_model.h"

#include "base/arena.h"
#include "base/pool.h"
#include "base/result.h"
#include "test.h"

#include <stdalign.h>
#include <stdbool.h>
#include <stdint.h>

#define MODEL_COUNT_MAX 5U
#define MODEL_BLOCK_SIZE_BYTES 512U

typedef struct model {
    bool used[MODEL_COUNT_MAX];
    uint64_t values[MODEL_COUNT_MAX];
} model;

static const bk_pool_options options = {
    .item_size_bytes = sizeof(uint64_t),
    .item_alignment_bytes = alignof(uint64_t),
    .count_max = MODEL_COUNT_MAX,
};

static uint32_t model_count(const model *expected) {
    uint32_t count = 0;
    for (uint32_t index = 0; index < MODEL_COUNT_MAX; index += 1) {
        if (expected->used[index]) count += 1;
    }
    return count;
}

static void model_acquire(model *expected, bk_pool *pool, uint64_t value) {
    const bool full = model_count(expected) == MODEL_COUNT_MAX;
    uint32_t index = UINT32_MAX;
    const bk_result result = bk_pool_acquire(pool, &index);
    TEST_CHECK(result == (full ? BK_LIMIT_REACHED : BK_OK));
    TEST_CHECK(full == (index == UINT32_MAX));
    if (full) return;

    TEST_CHECK(index < MODEL_COUNT_MAX);
    TEST_CHECK(!expected->used[index]);
    uint64_t *item = bk_pool_item(pool, index);
    TEST_CHECK(*item == 0);
    *item = value;
    expected->used[index] = true;
    expected->values[index] = value;
}

static void model_check(const model *expected, const bk_pool *pool) {
    TEST_CHECK(pool->count_used == model_count(expected));
    for (uint32_t index = 0; index < MODEL_COUNT_MAX; index += 1) {
        if (!expected->used[index]) continue;
        const uint64_t *item = bk_pool_item(pool, index);
        TEST_CHECK(*item == expected->values[index]);
    }
}

void pool_model_run(const uint8_t *actions, uint32_t action_count) {
    static alignas(BK_ARENA_ALIGNMENT_BYTES_MAX) uint8_t block[MODEL_BLOCK_SIZE_BYTES];
    bk_arena arena = bk_arena_open(block, MODEL_BLOCK_SIZE_BYTES);
    bk_pool pool;
    bk_pool_init(&pool, &arena, &options);
    bk_arena_seal(&arena);

    model expected = {.used = {false}};
    for (uint32_t step = 0; step < action_count; step += 1) {
        const uint32_t index = actions[step] % (MODEL_COUNT_MAX * 2U);
        const bool release = index < MODEL_COUNT_MAX && expected.used[index];
        if (release) {
            bk_pool_release(&pool, index);
            expected.used[index] = false;
        } else {
            model_acquire(&expected, &pool, (uint64_t)step + 1U);
        }
        model_check(&expected, &pool);
    }
    bk_arena_close(&arena);
}

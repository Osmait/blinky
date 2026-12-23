// The memory of the proposals, and whole sessions made by chance against a slow model.
#include "features/completion.h"

#include "base/arena.h"
#include "base/result.h"
#include "features/completion_session.h"
#include "features/completion_slow.h"
#include "features/completion_world.h"
#include "test.h"
#include "text/followers.h"

#include <stdalign.h>
#include <stdint.h>
#include <stdio.h>

#define BYTES_MAX 400U
#define RUNS 600U

static completion_world world;

// `docs/budgets/completion.md`, in tenths of MiB, for the usual limits.
static void as_much_memory_as_the_budget(void) {
    static const uint32_t items[] = {1000, 10000, 100000};
    static const uint32_t tenths[] = {4, 17, 144};
    completion_world_open(&world, "", &completion_world_limits);
    for (uint32_t index = 0; index < 3; index += 1) {
        const bk_completion_limits limits = bk_completion_usual_limits(items[index]);
        bk_arena arena = bk_arena_measure();
        bk_completion measured;
        TEST_CHECK(
            bk_completion_create(&measured, &arena, &limits, &world.editor, &world.picks) == BK_OK);
        const uint64_t bytes = arena.used_bytes + sizeof(measured);
        (void)printf("%u proposals: %llu bytes\n", items[index], (unsigned long long)bytes);
        const uint64_t mine = (bytes * 10U + (1U << 19U)) >> 20U;
        TEST_CHECK(mine == tenths[index]);
    }
    completion_world_close(&world);
}

// The document has room for some followers, and the proposals of an editor are one.
static void too_many_for_a_document(void) {
    static completion_world others[BK_FOLLOWERS_MAX];
    completion_world_open(&world, "", &completion_world_limits);
    uint32_t count = 0;
    static alignas(BK_ARENA_ALIGNMENT_BYTES_MAX) uint8_t memory[BK_FOLLOWERS_MAX][1U << 18U];
    bk_result result = BK_OK;
    while (count < BK_FOLLOWERS_MAX && result == BK_OK) {
        bk_arena arena = bk_arena_open(memory[count], sizeof(memory[count]));
        result = bk_completion_create(&others[count].completion, &arena, &completion_world_limits,
            &world.editor, &world.picks);
        if (result == BK_OK) count += 1;
    }
    TEST_CHECK(result == BK_LIMIT_REACHED);
    TEST_CHECK(count > 0);
    for (uint32_t index = 0; index < count; index += 1) {
        bk_completion_close(&others[index].completion);
    }
    completion_world_type(&world, "a");
    completion_world_text(&world, "a");
    completion_world_close(&world);
}

static void as_the_slow_one(void) {
    static uint8_t bytes[BYTES_MAX];
    test_random random = {.state = 17};
    for (uint32_t run = 0; run < RUNS; run += 1) {
        const uint32_t count = test_random_next(&random) % BYTES_MAX;
        for (uint32_t at = 0; at < count; at += 1) bytes[at] = (uint8_t)test_random_next(&random);
        completion_slow_run(bytes, count);
    }
}

int main(void) {
    static const test_case cases[] = {
        TEST_CASE(as_much_memory_as_the_budget),
        TEST_CASE(too_many_for_a_document),
        TEST_CASE(as_the_slow_one),
    };
    return test_run(cases, sizeof(cases) / sizeof(cases[0]));
}

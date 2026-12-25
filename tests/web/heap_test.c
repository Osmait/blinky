#include "web/heap.h"

#include "base/assert.h"
#include "base/memory.h"
#include "test.h"
#include "web/check.h"
#include "web/heap_model.h"

#include <stdalign.h>
#include <stdbool.h>
#include <stddef.h>
#include <stdint.h>

#define SEEDS 200U
#define ACTIONS 4000U

static alignas(WEB_HEAP_UNIT) uint8_t memory[2U * WEB_HEAP_PAGE_BYTES];

// As an assertion of the core, which is what `TEST_CHECK_ASSERTS` looks for.
void web_fail(const char *condition, const char *file, uint32_t line) {
    bk_assert_fail(condition, file, line);
}

static bool grow_two(void *context, uint64_t bytes) {
    uint64_t *left = context;
    if (bytes > *left) return false;
    *left -= bytes;
    return true;
}

static void random_actions_equal_the_model(void) {
    static uint8_t actions[ACTIONS];
    for (uint32_t seed = 0; seed < SEEDS; seed += 1) {
        test_random random = {.state = seed};
        for (uint32_t at = 0; at < ACTIONS; at += 1) {
            actions[at] = (uint8_t)test_random_next(&random);
        }
        web_heap_model_run(actions, ACTIONS);
    }
}

static void without_memory_nothing_changes(void) {
    uint64_t left = sizeof(memory);
    web_heap heap = web_heap_open(memory, grow_two, &left);
    TEST_CHECK(web_heap_take(&heap, 100) == memory);
    TEST_CHECK(web_heap_take(&heap, sizeof(memory)) == NULL);
    TEST_CHECK(web_heap_take(&heap, UINT64_C(1) << 40U) == NULL);
    TEST_CHECK(heap.used_bytes == 128U);
    TEST_CHECK(web_heap_take(&heap, sizeof(memory) - 128U) == &memory[128]);
    TEST_CHECK(web_heap_take(&heap, 1) == NULL);
    web_heap_give(&heap, memory, 100);
    TEST_CHECK(web_heap_take(&heap, 128) == memory);
}

// MemorySanitizer has to see a block as new, also if somebody had those bytes before.
static void a_block_has_nothing_written(void) {
    uint64_t left = sizeof(memory);
    web_heap heap = web_heap_open(memory, grow_two, &left);
    for (uint32_t turn = 0; turn < 2; turn += 1) {
        uint8_t *block = web_heap_take(&heap, 100);
        TEST_CHECK(block == memory);
#ifdef BK_MSAN
        TEST_CHECK(__msan_test_shadow(block, 100) == 0);
#endif
        for (uint32_t at = 0; at < 100; at += 1) block[at] = 1;
        web_heap_give(&heap, block, 100);
    }
}

static void give_twice(void) {
    uint64_t left = sizeof(memory);
    web_heap heap = web_heap_open(memory, grow_two, &left);
    void *first = web_heap_take(&heap, 64);
    void *second = web_heap_take(&heap, 64);
    web_heap_give(&heap, first, 64);
    web_heap_give(&heap, first, 64);
    web_heap_give(&heap, second, 64);
}

static void give_another(void) {
    uint64_t left = sizeof(memory);
    web_heap heap = web_heap_open(memory, grow_two, &left);
    (void)web_heap_take(&heap, 128);
    web_heap_give(&heap, &memory[32], 32);
}

static void misuse_stops_the_program(void) {
    TEST_CHECK_ASSERTS(give_twice, "<= next");
    TEST_CHECK_ASSERTS(give_another, "% WEB_HEAP_UNIT == 0");
}

int main(void) {
    static const test_case cases[] = {
        TEST_CASE(random_actions_equal_the_model),
        TEST_CASE(without_memory_nothing_changes),
        TEST_CASE(a_block_has_nothing_written),
        TEST_CASE(misuse_stops_the_program),
    };
    return test_run(cases, sizeof(cases) / sizeof(cases[0]));
}

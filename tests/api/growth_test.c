// The block of an object that grew, and how much more its limit is.
#include "api/growth.h"

#include "base/arena.h"
#include "base/result.h"
#include "blinky.h"
#include "test.h"
#include "text/app.h"
#include "text/document.h"
#include "text/growers.h"

#include <stdbool.h>
#include <stddef.h>
#include <stdint.h>

static bk_result nothing_prepare(void *context, uint64_t text_bytes_max) {
    (void)context;
    (void)text_bytes_max;
    return BK_OK;
}

static void nothing_finish(void *context, bool is_good) {
    (void)context;
    (void)is_good;
}

static void a_limit_never_goes_down(void) {
    TEST_CHECK(bk_api_growth_limit(10, 3, 5, 100) == 15);
    TEST_CHECK(bk_api_growth_limit(10, 30, 5, 100) == 35); // It was full.
    TEST_CHECK(bk_api_growth_limit(10, 3, 0, 100) == 10);
    TEST_CHECK(bk_api_growth_limit(10, 3, 200, 100) == 100);
    TEST_CHECK(bk_api_growth_limit(100, 3, 1, 100) == 100);
    TEST_CHECK(bk_api_growth_limit(10, UINT32_MAX, UINT32_MAX, UINT32_MAX) == UINT32_MAX);
}

static bk_result ask(api_growth *self, const blk_allocator *allocator, uint32_t bytes) {
    bk_arena arena = bk_arena_measure();
    (void)bk_arena_take(&arena, bytes, 8);
    return bk_api_growth_take(self, allocator, &arena, bytes);
}

static void there_is_one_block_at_most(void) {
    app_memory memory = {.alive = 0};
    bk_document *document = app_document(&memory, "a", 1000);
    const blk_allocator allocator = app_allocator(&memory);
    const uint32_t alive = memory.alive;
    api_growth self;
    bk_api_growth_open(&self, document,
        (bk_grower){.context = &self, .prepare = nothing_prepare, .finish = nothing_finish});
    TEST_CHECK(!bk_api_growth_is_ready(&self));
    for (uint32_t turn = 1; turn < 4; turn += 1) {
        TEST_CHECK(ask(&self, &allocator, turn * 64U) == BK_OK);
        TEST_CHECK(bk_api_growth_is_ready(&self) && self.next_max == turn * 64U);
        const bk_arena arena = bk_api_growth_arena(&self);
        TEST_CHECK(arena.memory == self.next);
        bk_api_growth_end(&self, &allocator, true);
        TEST_CHECK(self.memory == arena.memory && memory.alive == alive + 1U);
    }
    // One that did not go on gives back what it asked for, and keeps what it had.
    const void *before = self.memory;
    TEST_CHECK(ask(&self, &allocator, 1024) == BK_OK);
    bk_api_growth_end(&self, &allocator, false);
    TEST_CHECK(self.memory == before && memory.alive == alive + 1U);
    memory.fails_at = memory.allocations + 1U;
    TEST_CHECK(ask(&self, &allocator, 1024) == BK_OUT_OF_MEMORY);
    TEST_CHECK(!bk_api_growth_is_ready(&self) && self.memory == before);
    bk_api_growth_close(&self, &allocator);
    TEST_CHECK(memory.alive == alive);
    TEST_CHECK(bk_document_destroy(document) == BK_OK);
}

int main(void) {
    static const test_case cases[] = {
        TEST_CASE(a_limit_never_goes_down), TEST_CASE(there_is_one_block_at_most)};
    return test_run(cases, sizeof(cases) / sizeof(cases[0]));
}

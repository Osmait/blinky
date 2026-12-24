#include "base/app_memory.h"

#include "base/arena.h"
#include "base/result.h"
#include "blinky.h"
#include "test.h"

#include <stdalign.h>
#include <stdbool.h>
#include <stddef.h>
#include <stdint.h>

#define BLOCK_BYTES 1024U

// An app that has one block, and may give nothing.
typedef struct app {
    alignas(BK_ARENA_ALIGNMENT_BYTES_MAX) uint8_t block[BLOCK_BYTES];
    uint64_t given_bytes;
    uint64_t released_bytes;
    bool is_empty;
} app;

static void *app_allocate(void *context, uint64_t size_bytes, uint64_t alignment_bytes) {
    app *self = context;
    TEST_CHECK(alignment_bytes == BK_ARENA_ALIGNMENT_BYTES_MAX);
    if (self->is_empty || size_bytes > BLOCK_BYTES) return NULL;
    self->given_bytes = size_bytes;
    return self->block;
}

static void app_release(
    void *context, void *memory, uint64_t size_bytes, uint64_t alignment_bytes) {
    app *self = context;
    TEST_CHECK(memory == (void *)self->block);
    TEST_CHECK(alignment_bytes == BK_ARENA_ALIGNMENT_BYTES_MAX);
    // It is all of the app again, also what was between the pieces.
    for (uint32_t index = 0; index < size_bytes; index += 1) self->block[index] = 0xAA;
    self->released_bytes = size_bytes;
}

typedef struct thing {
    blk_allocator allocator;
    uint64_t size_bytes;
    uint32_t *numbers;
} thing;

static thing *thing_layout(bk_arena *arena) {
    thing *self = bk_arena_take(arena, sizeof(thing), alignof(thing));
    uint32_t *numbers = bk_arena_take(arena, 5U * sizeof(uint32_t), alignof(uint32_t));
    if (self != NULL) self->numbers = numbers;
    return self;
}

static void a_block_is_as_large_as_the_measure(void) {
    static app self;
    self = (app){.is_empty = false};
    const blk_allocator allocator = {
        .context = &self, .allocate = app_allocate, .release = app_release};
    bk_arena arena = bk_arena_measure();
    TEST_CHECK(thing_layout(&arena) == NULL);
    const uint64_t measured = arena.used_bytes;
    TEST_CHECK(bk_app_memory_take(&allocator, &arena) == BK_OK);
    TEST_CHECK(!bk_arena_is_measuring(&arena));
    TEST_CHECK(self.given_bytes == measured);
    thing *made = thing_layout(&arena);
    bk_arena_seal(&arena);
    TEST_CHECK(arena.used_bytes == measured);
    made->allocator = allocator;
    made->size_bytes = arena.size_bytes;
    made->numbers[4] = 7;
    // The allocator is inside of what goes.
    bk_app_memory_release(&made->allocator, made, made->size_bytes);
    TEST_CHECK(self.released_bytes == measured);
}

static void without_memory_the_arena_still_measures(void) {
    static app self;
    self = (app){.is_empty = true};
    blk_allocator allocator = {.context = &self, .allocate = app_allocate, .release = app_release};
    bk_arena arena = bk_arena_measure();
    (void)thing_layout(&arena);
    const uint64_t measured = arena.used_bytes;
    TEST_CHECK(bk_app_memory_take(&allocator, &arena) == BK_OUT_OF_MEMORY);
    allocator.release = NULL;
    TEST_CHECK(bk_app_memory_take(&allocator, &arena) == BK_INVALID);
    allocator = (blk_allocator){.context = NULL};
    TEST_CHECK(!bk_app_allocator_is_good(&allocator));
    TEST_CHECK(bk_app_memory_take(&allocator, &arena) == BK_INVALID);
    TEST_CHECK(bk_arena_is_measuring(&arena));
    TEST_CHECK(arena.used_bytes == measured);
    TEST_CHECK(self.given_bytes == 0);
}

int main(void) {
    static const test_case cases[] = {
        TEST_CASE(a_block_is_as_large_as_the_measure),
        TEST_CASE(without_memory_the_arena_still_measures),
    };
    return test_run(cases, sizeof(cases) / sizeof(cases[0]));
}

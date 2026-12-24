#include "base/arena.h"

#include "base/memory.h"
#include "test.h"

#include <stdalign.h>
#include <stddef.h>
#include <stdint.h>

#define BLOCK_SIZE_BYTES 256U

static alignas(BK_ARENA_ALIGNMENT_BYTES_MAX) uint8_t block[BLOCK_SIZE_BYTES];

// What an object does when it is created. It runs once to measure and once for real.
static uint64_t *object_take(bk_arena *arena) {
    uint8_t *letters = bk_arena_take(arena, 3, 1);
    uint64_t *number = bk_arena_take(arena, sizeof(uint64_t), alignof(uint64_t));
    TEST_CHECK((letters == NULL) == (number == NULL));
    return number;
}

static void what_is_measured_is_what_is_used(void) {
    bk_arena measured = bk_arena_measure();
    TEST_CHECK(bk_arena_is_measuring(&measured));
    TEST_CHECK(object_take(&measured) == NULL);
    TEST_CHECK(measured.used_bytes >= 3 + sizeof(uint64_t));

    bk_arena arena = bk_arena_open(block, measured.used_bytes);
    TEST_CHECK(!bk_arena_is_measuring(&arena));
    uint64_t *number = object_take(&arena);
    TEST_CHECK((uintptr_t)number % alignof(uint64_t) == 0);
    *number = UINT64_MAX;
    TEST_CHECK(arena.used_bytes == arena.size_bytes);
    bk_arena_seal(&arena);
    bk_memory_allow(arena.memory, arena.size_bytes);
}

static void closing_gives_back_the_whole_block(void) {
    bk_arena arena = bk_arena_open(block, BLOCK_SIZE_BYTES);
    bk_memory_allow(arena.memory, arena.size_bytes);
    for (uint32_t index = 0; index < BLOCK_SIZE_BYTES; index += 1) block[index] = 0;
    TEST_CHECK(block[BLOCK_SIZE_BYTES - 1] == 0);
}

static void take_too_much(void) {
    bk_arena arena = bk_arena_open(block, 64);
    (void)bk_arena_take(&arena, 65, 1);
}

static void take_after_seal(void) {
    bk_arena arena = bk_arena_open(block, BLOCK_SIZE_BYTES);
    bk_arena_seal(&arena);
    (void)bk_arena_take(&arena, 1, 1);
}

static void open_misaligned(void) {
    (void)bk_arena_open(&block[1], 64);
}

static void misuse_stops_the_program(void) {
    TEST_CHECK_ASSERTS(take_too_much, "taken_bytes <= arena->size_bytes - start_bytes");
    TEST_CHECK_ASSERTS(take_after_seal, "!arena->sealed");
    TEST_CHECK_ASSERTS(open_misaligned, "BK_ARENA_ALIGNMENT_BYTES_MAX == 0");
}

int main(void) {
    static const test_case cases[] = {
        TEST_CASE(what_is_measured_is_what_is_used),
        TEST_CASE(closing_gives_back_the_whole_block),
        TEST_CASE(misuse_stops_the_program),
    };
    return test_run(cases, sizeof(cases) / sizeof(cases[0]));
}

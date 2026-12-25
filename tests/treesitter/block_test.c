#include "treesitter/block.h"

#include "base/memory.h" // IWYU pragma: keep, for what the sanitizers answer
#include "block_check.h"
#include "test.h"

#include <stdalign.h>
#include <stdbool.h>
#include <stddef.h>
#include <stdint.h>
#include <string.h>

#define BLOCK_BYTES 65536U
#define PIECES_MAX 64U
#define STACK_BYTES (64U << 10U)

static alignas(TS_BLOCK_ALIGNMENT_BYTES) uint8_t memory[BLOCK_BYTES];

typedef struct piece {
    uint8_t *bytes;
    uint32_t size;
    uint8_t fill;
} piece;

typedef struct session {
    bk_ts_block *block;
    test_random random;
    piece pieces[PIECES_MAX];
    uint32_t steps;
    uint32_t size_max;
} session;

static void piece_check(const piece *own) {
    for (uint32_t at = 0; at < own->size; at += 1) TEST_CHECK(own->bytes[at] == own->fill);
}

static void piece_write(piece *own, uint32_t size, uint8_t fill) {
    // As what `malloc` gives: the scanners of the grammars may put anything there.
    TEST_CHECK((uintptr_t)own->bytes % 16U == 0);
    TEST_CHECK((uintptr_t)own->bytes % alignof(max_align_t) == 0);
    TEST_CHECK(own->bytes >= memory);
    TEST_CHECK(own->bytes + size <= memory + BLOCK_BYTES);
    own->size = size;
    own->fill = fill;
    memset(own->bytes, fill, size);
}

// Asks, changes the size and gives back at random. What each piece has never changes.
static void session_go(void *context) {
    session *self = context;
    for (uint32_t step = 0; step < self->steps; step += 1) {
        piece *own = &self->pieces[test_random_next(&self->random) % PIECES_MAX];
        const uint32_t size = test_random_next(&self->random) % self->size_max;
        const uint8_t fill = (uint8_t)test_random_next(&self->random);
        if (own->bytes == NULL) {
            own->bytes = blk_ts_block_malloc(size);
            piece_write(own, size, fill);
        } else if (test_random_next(&self->random) % 2U == 0) {
            const piece before = *own;
            own->bytes = blk_ts_block_realloc(own->bytes, size);
            own->size = size < before.size ? size : before.size;
            piece_check(own);
            piece_write(own, size, fill);
        } else {
            piece_check(own);
            blk_ts_block_free(own->bytes);
            own->bytes = NULL;
        }
        block_check(self->block);
    }
}

static void random_pieces(void) {
    bk_ts_block block;
    bk_ts_block_open(&block, memory, BLOCK_BYTES, STACK_BYTES);
    uint32_t full = 0;
    for (uint32_t round = 0; round < 200U; round += 1) {
        session self = {.block = &block, .random = {.state = round + 1U}, .steps = 300};
        self.size_max = round % 2U == 0 ? 200U : 6000U; // The second ones do not fit.
        const bk_ts_block_end end = bk_ts_block_run(&block, session_go, &self);
        TEST_CHECK(end == TS_BLOCK_DONE || end == TS_BLOCK_FULL);
        TEST_CHECK(round % 2U != 0 || end == TS_BLOCK_DONE);
        if (end == TS_BLOCK_FULL) {
            full += 1;
            TEST_CHECK(block.used_bytes == 0);
        }
        block_check(&block);
        bk_ts_block_drop(&block);
    }
    TEST_CHECK(full > 50U);
}

static _Noreturn void ask_for_all(void *context) {
    uint32_t *count = context;
    for (;;) {
        (void)blk_ts_block_calloc(1, 1000);
        *count += 1;
    }
}

static void a_full_one_is_empty_again(void) {
    bk_ts_block block;
    bk_ts_block_open(&block, memory, BLOCK_BYTES, STACK_BYTES);
    for (uint32_t round = 0; round < 3U; round += 1) {
        uint32_t count = 0;
        TEST_CHECK(bk_ts_block_run(&block, ask_for_all, &count) == TS_BLOCK_FULL);
        TEST_CHECK(count == (BLOCK_BYTES - 16U) / 1008U);
        TEST_CHECK(block.used_bytes == 0);
    }
}

static _Noreturn void break_it(void *context) {
    (void)context;
    blk_ts_block_broken();
}

static void go_deep(void *context) {
    (void)context;
    // As if there were many calls: the end of the stack is here.
    bk_ts_block *block = context;
    block->stack_end = UINTPTR_MAX;
    blk_ts_block_check_stack();
}

static void look_at_the_stack(void *context) {
    TEST_CHECK(context == NULL);
    blk_ts_block_check_stack();
}

// The last addresses are never for a work, however much it may use: with zero as the end no stack
// would ever be too deep.
static void where_the_stack_ends(void) {
    const uint32_t left = TS_BLOCK_STACK_LEFT_BYTES;
    TEST_CHECK(bk_ts_block_stack_end(1U << 20U, 1U << 18U) == (1U << 20U) - (1U << 18U));
    TEST_CHECK(bk_ts_block_stack_end(1U << 16U, 1U << 18U) == left);
    TEST_CHECK(bk_ts_block_stack_end(1U << 18U, 1U << 18U) == left);
    TEST_CHECK(bk_ts_block_stack_end((1U << 18U) + 1U, 1U << 18U) == left);
    TEST_CHECK(bk_ts_block_stack_end(100, UINT32_MAX) == left);
    bk_ts_block block;
    bk_ts_block_open(&block, memory, BLOCK_BYTES, STACK_BYTES);
    TEST_CHECK(bk_ts_block_run(&block, look_at_the_stack, NULL) == TS_BLOCK_DONE);
}

static void ask_too_much(void *context) {
    (void)blk_ts_block_calloc(SIZE_MAX / 2U, 4);
    TEST_CHECK(context == NULL);
}

static void the_other_ends(void) {
    bk_ts_block block;
    bk_ts_block_open(&block, memory, BLOCK_BYTES, STACK_BYTES);
    TEST_CHECK(bk_ts_block_run(&block, break_it, NULL) == TS_BLOCK_BROKEN);
    TEST_CHECK(bk_ts_block_run(&block, go_deep, &block) == TS_BLOCK_TOO_DEEP);
    TEST_CHECK(bk_ts_block_run(&block, ask_too_much, NULL) == TS_BLOCK_FULL);
    block.fails_at = block.calls + 1U;
    uint32_t count = 0;
    TEST_CHECK(bk_ts_block_run(&block, ask_for_all, &count) == TS_BLOCK_FULL);
    TEST_CHECK(count == 0);
}

// Whether nobody may touch a byte. Only AddressSanitizer knows it, and without it all of them are.
static bool is_closed(const uint8_t *byte) {
#ifdef BK_ASAN
    return __asan_address_is_poisoned(byte) != 0;
#else
    return byte != NULL;
#endif
}

static void change_sizes(void *context) {
    static const uint32_t sizes[] = {100, 0, 24, 984, 990, 999, 1000, 1100, 3000};
    const bk_ts_block *block = context;
    for (uint32_t index = 0; index < sizeof(sizes) / sizeof(sizes[0]); index += 1) {
        uint8_t *bytes = blk_ts_block_malloc(1000);
        bytes = blk_ts_block_realloc(bytes, sizes[index]);
        for (uint32_t at = 0; at < 4000U; at += 1) {
            if (at >= sizes[index]) TEST_CHECK(is_closed(&bytes[at]));
        }
        memset(bytes, 1, sizes[index]);
        block_check(block);
        blk_ts_block_free(bytes);
    }
}

// What a piece leaves when it gets smaller is of nobody, and there is the header of a free chunk.
static void the_rest_of_a_smaller_one_is_closed(void) {
    bk_ts_block block;
    bk_ts_block_open(&block, memory, BLOCK_BYTES, STACK_BYTES);
    TEST_CHECK(bk_ts_block_run(&block, change_sizes, &block) == TS_BLOCK_DONE);
}

// Whether nobody wrote a byte. Only MemorySanitizer knows it, and without it none of them is.
static bool is_new(const uint8_t *bytes, uint32_t at) {
#ifdef BK_MSAN
    return __msan_test_shadow(&bytes[at], 1) == 0;
#else
    return bytes != NULL && at < BLOCK_BYTES;
#endif
}

static void use_again(void *context) {
    TEST_CHECK(context == NULL);
    uint8_t *bytes = blk_ts_block_malloc(1000);
    memset(bytes, 1, 1000);
    blk_ts_block_free(bytes);
    bytes = blk_ts_block_malloc(500);
    for (uint32_t at = 0; at < 500U; at += 1) TEST_CHECK(is_new(bytes, at));
    memset(bytes, 1, 500);
    bytes = blk_ts_block_realloc(bytes, 900);
    TEST_CHECK(bytes[499] == 1);
    for (uint32_t at = 500; at < 900U; at += 1) TEST_CHECK(is_new(bytes, at));
}

// What the one before wrote there says nothing about the next one.
static void memory_that_comes_again_is_new(void) {
    bk_ts_block block;
    bk_ts_block_open(&block, memory, BLOCK_BYTES, STACK_BYTES);
    TEST_CHECK(bk_ts_block_run(&block, use_again, NULL) == TS_BLOCK_DONE);
}

static void outside_of_a_run(void) {
    (void)blk_ts_block_malloc(8);
}

static void only_inside_of_a_run(void) {
    TEST_CHECK_ASSERTS(outside_of_a_run, "block != NULL");
}

int main(void) {
    static const test_case cases[] = {
        TEST_CASE(random_pieces),
        TEST_CASE(a_full_one_is_empty_again),
        TEST_CASE(the_other_ends),
        TEST_CASE(where_the_stack_ends),
        TEST_CASE(the_rest_of_a_smaller_one_is_closed),
        TEST_CASE(memory_that_comes_again_is_new),
        TEST_CASE(only_inside_of_a_run),
    };
    return test_run(cases, sizeof(cases) / sizeof(cases[0]));
}

#include "text/blocks.h"

#include "base/arena.h"
#include "base/tree_nodes.h"
#include "base/utf8.h"
#include "test.h"

#include <stdalign.h>
#include <stdbool.h>
#include <stddef.h>
#include <stdint.h>
#include <string.h>

#define BLOCKS 4U

static alignas(BK_ARENA_ALIGNMENT_BYTES_MAX) uint8_t memory[16384];

static bk_blocks blocks_create(void) {
    bk_arena arena = bk_arena_open(memory, sizeof(memory));
    bk_blocks blocks = bk_blocks_empty(BK_BLOCK_LOG2_MIN);
    bk_blocks_add(&blocks, &arena, BLOCKS);
    bk_blocks_tail_next(&blocks, 0);
    return blocks;
}

// Letters of every size, with a line break now and then, until the block is full.
static bk_tree_item block_fill(bk_blocks *blocks) {
    static const char *const letters[] = {
        "a", "\xC3\xB1", "\xE4\xBD\xA0", "\xF0\x9F\x98\x80", "\n"};
    uint8_t *to = bk_blocks_tail(blocks);
    const uint32_t room = bk_blocks_tail_room(blocks);
    uint32_t size = 0;
    for (uint32_t step = 0; room - size >= 4U; step += 1) {
        for (const char *byte = letters[step * 7U % 5U]; *byte != '\0'; byte += 1) {
            to[size] = (uint8_t)*byte;
            size += 1;
        }
    }
    return bk_blocks_commit(blocks, size);
}

static void the_sums_of_any_part_are_right(void) {
    bk_blocks blocks = blocks_create();
    const bk_tree_item piece = block_fill(&blocks);
    const bk_block_places places = bk_blocks_places(&blocks);
    const uint8_t *text = bk_block_letters(&places, piece.slot);
    const uint32_t size = piece.sums.of[BK_SUM_BYTES];
    for (uint32_t start = 0; start < size; start += 5) {
        for (uint32_t end = start; end < size; end += 7) {
            const bk_tree_sums found = bk_block_sums(&places, piece.slot + start, end - start);
            const bk_utf8_counts expected = bk_utf8_count(&text[start], end - start);
            TEST_CHECK(found.of[BK_SUM_BYTES] == end - start);
            TEST_CHECK(found.of[BK_SUM_BREAKS] == expected.breaks);
            TEST_CHECK(found.of[BK_SUM_POINTS] == expected.points);
            TEST_CHECK(found.of[BK_SUM_UNITS] == expected.units);
        }
    }
}

static void any_goal_is_found(void) {
    bk_blocks blocks = blocks_create();
    const bk_tree_item piece = block_fill(&blocks);
    const bk_block_places places = bk_blocks_places(&blocks);
    const uint8_t *text = bk_block_letters(&places, piece.slot);
    for (uint32_t sum = BK_SUM_BREAKS; sum <= BK_SUM_UNITS; sum += 1) {
        for (uint32_t goal = 0; goal <= piece.sums.of[sum]; goal += 1) {
            const uint32_t at = bk_block_locate(&places, &piece, sum, goal);
            const uint32_t before = bk_block_sums(&places, piece.slot, at).of[sum];
            const bool is_pair_cut = sum == BK_SUM_UNITS && before + 1U == goal;
            TEST_CHECK(before == goal || is_pair_cut);
            TEST_CHECK(!is_pair_cut || text[at] >= 0xF0);
            TEST_CHECK(sum != BK_SUM_BREAKS || at == 0 || text[at - 1U] == '\n');
        }
    }
}

static void a_block_waits_for_the_snapshots(void) {
    bk_blocks blocks = blocks_create();
    const bk_tree_item piece = block_fill(&blocks);
    bk_blocks_tail_next(&blocks, 3);
    TEST_CHECK(blocks.count_free == BLOCKS - 2U);
    bk_blocks_drop(&blocks, &piece, 3);
    TEST_CHECK(blocks.waiting_bytes == piece.sums.of[BK_SUM_BYTES]);
    TEST_CHECK(!bk_blocks_collect(&blocks, 3, 8)); // A snapshot of that age may read it.
    TEST_CHECK(bk_blocks_collect(&blocks, 4, 8));
    TEST_CHECK(blocks.count_free == BLOCKS - 1U);
    TEST_CHECK(blocks.written_bytes == 0);
}

static void drop_twice(void) {
    bk_blocks blocks = blocks_create();
    const bk_tree_item piece = block_fill(&blocks);
    bk_blocks_drop(&blocks, &piece, 0);
    bk_blocks_drop(&blocks, &piece, 0);
}

static void start_inside_a_letter(void) {
    bk_blocks blocks = blocks_create();
    (void)memcpy(bk_blocks_tail(&blocks), "\x80", 1);
    (void)bk_blocks_commit(&blocks, 1);
}

static void misuse_stops_the_program(void) {
    TEST_CHECK_ASSERTS(drop_twice, "live_bytes >= size_bytes");
    TEST_CHECK_ASSERTS(start_inside_a_letter, "bk_utf8_is_tail");
}

int main(void) {
    static const test_case cases[] = {
        TEST_CASE(the_sums_of_any_part_are_right),
        TEST_CASE(any_goal_is_found),
        TEST_CASE(a_block_waits_for_the_snapshots),
        TEST_CASE(misuse_stops_the_program),
    };
    return test_run(cases, sizeof(cases) / sizeof(cases[0]));
}

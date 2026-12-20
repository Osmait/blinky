#include "base/tree.h"

#include "base/arena.h"
#include "base/tree_model.h"
#include "base/tree_nodes.h"
#include "test.h"

#include <stdalign.h>
#include <stddef.h>
#include <stdint.h>

#define ACTION_BYTES 16384U
#define SEED_COUNT 24U
#define BLOCK_BYTES 65536U

static alignas(BLK_ARENA_ALIGNMENT_BYTES_MAX) uint8_t block[BLOCK_BYTES];

static blk_tree_nodes nodes_create(void) {
    blk_arena arena = blk_arena_open(block, BLOCK_BYTES);
    blk_tree_nodes nodes = blk_tree_nodes_empty();
    blk_tree_nodes_add(&nodes, &arena, 4U * BLK_TREE_CHUNK_NODES);
    return nodes;
}

static blk_tree_sums bytes(uint32_t count) {
    return (blk_tree_sums){.of = {count, 0, count, count}};
}

static uint32_t insert(blk_tree_nodes *nodes, uint32_t *root, uint32_t place, uint32_t slot) {
    const blk_tree_item item = {.slot = slot, .sums = bytes(10)};
    const blk_tree_change change = {
        .start = bytes(place), .end = bytes(place), .item = &item, .tree = BLK_TREE_NONE};
    blk_tree_run removed;
    return blk_tree_replace(nodes, root, &change, &removed);
}

static void random_changes_equal_the_model(void) {
    static uint8_t actions[ACTION_BYTES];
    for (uint32_t seed = 0; seed < SEED_COUNT; seed += 1) {
        test_random random = {.state = seed};
        for (uint32_t index = 0; index < ACTION_BYTES; index += 1) {
            actions[index] = (uint8_t)test_random_next(&random);
        }
        tree_model_run(actions, ACTION_BYTES);
    }
}

static void an_empty_tree_has_no_sums(void) {
    const blk_tree_nodes nodes = nodes_create();
    TEST_CHECK(blk_tree_total(&nodes, BLK_TREE_NONE).of[0] == 0);
    blk_tree_check(&nodes, BLK_TREE_NONE);
}

static void typing_makes_one_item_longer(void) {
    blk_tree_nodes nodes = nodes_create();
    uint32_t root = BLK_TREE_NONE;
    for (uint32_t step = 0; step < 100; step += 1) {
        TEST_CHECK(insert(&nodes, &root, step * 10U, step * 10U) == BLK_TREE_NONE);
    }
    TEST_CHECK(blk_tree_node_at(&nodes, root)->count == 1);
    TEST_CHECK(blk_tree_total(&nodes, root).of[0] == 1000);
}

static void an_old_version_does_not_change(void) {
    blk_tree_nodes nodes = nodes_create();
    uint32_t root = BLK_TREE_NONE;
    (void)insert(&nodes, &root, 0, 100);
    const uint32_t old = root;
    blk_tree_retain(&nodes, old);
    (void)insert(&nodes, &root, 5, 200);
    TEST_CHECK(root != old);
    TEST_CHECK(blk_tree_total(&nodes, old).of[0] == 10);
    TEST_CHECK(blk_tree_total(&nodes, root).of[0] == 20);
    TEST_CHECK(blk_tree_node_at(&nodes, root)->count == 3);
}

// The fuzzer found it: an assertion said that a tree never enters next to itself.
static void a_tree_enters_next_to_itself(void) {
    blk_tree_nodes nodes = nodes_create();
    uint32_t root = BLK_TREE_NONE;
    (void)insert(&nodes, &root, 0, 100);
    blk_tree_retain(&nodes, root);
    const blk_tree_change change = {.start = bytes(10), .end = bytes(10), .tree = root};
    TEST_CHECK(nodes.count_free >= blk_tree_nodes_needed(&nodes, root, root));
    blk_tree_run removed;
    (void)blk_tree_replace(&nodes, &root, &change, &removed);
    blk_tree_check(&nodes, root);
    TEST_CHECK(blk_tree_total(&nodes, root).of[0] == 20);
}

static void find_in_nothing(void) {
    const blk_tree_nodes nodes = nodes_create();
    const blk_tree_goal goal = {.sum = 0, .target = 0, .ends_inside = false};
    (void)blk_tree_find(&nodes, BLK_TREE_NONE, &goal);
}

static void change_after_the_end(void) {
    blk_tree_nodes nodes = nodes_create();
    uint32_t root = BLK_TREE_NONE;
    (void)insert(&nodes, &root, 0, 100);
    (void)insert(&nodes, &root, 11, 200);
}

static void check_wrong_sum(void) {
    blk_tree_nodes nodes = nodes_create();
    uint32_t root = BLK_TREE_NONE;
    for (uint32_t step = 0; step < 40; step += 1) (void)insert(&nodes, &root, 0, step * 20U);
    blk_tree_node_at(&nodes, root)->sums[1][0] += 1;
    blk_tree_check(&nodes, root);
}

static void misuse_stops_the_program(void) {
    TEST_CHECK_ASSERTS(find_in_nothing, "root != BLK_TREE_NONE");
    TEST_CHECK_ASSERTS(change_after_the_end, "end <= size");
    TEST_CHECK_ASSERTS(check_wrong_sum, "total.of[sum] == item.sums.of[sum]");
}

int main(void) {
    static const test_case cases[] = {
        TEST_CASE(an_empty_tree_has_no_sums),
        TEST_CASE(typing_makes_one_item_longer),
        TEST_CASE(an_old_version_does_not_change),
        TEST_CASE(a_tree_enters_next_to_itself),
        TEST_CASE(random_changes_equal_the_model),
        TEST_CASE(misuse_stops_the_program),
    };
    return test_run(cases, sizeof(cases) / sizeof(cases[0]));
}

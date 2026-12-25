#include "base/tree.h"

#include "base/arena.h"
#include "base/tree_check.h"
#include "base/tree_model.h"
#include "base/tree_nodes.h"
#include "test.h"

#include <stdalign.h>
#include <stddef.h>
#include <stdint.h>

#define ACTION_BYTES 16384U
#define SEED_COUNT 24U
#define BLOCK_BYTES 65536U

static alignas(BK_ARENA_ALIGNMENT_BYTES_MAX) uint8_t block[BLOCK_BYTES];

static bk_tree_nodes nodes_create(void) {
    bk_arena arena = bk_arena_open(block, BLOCK_BYTES);
    bk_tree_nodes nodes = bk_tree_nodes_empty();
    bk_tree_nodes_add(&nodes, &arena, 4U * BK_TREE_CHUNK_NODES);
    return nodes;
}

static bk_tree_sums bytes(uint32_t count) {
    return (bk_tree_sums){.of = {count, 0, count, count}};
}

static uint32_t insert(bk_tree_nodes *nodes, uint32_t *root, uint32_t place, uint32_t slot) {
    const bk_tree_item item = {.slot = slot, .sums = bytes(10)};
    const bk_tree_change change = {
        .start = bytes(place), .end = bytes(place), .item = &item, .tree = BK_TREE_NONE};
    bk_tree_run removed;
    return bk_tree_replace(nodes, root, &change, &removed);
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
    const bk_tree_nodes nodes = nodes_create();
    TEST_CHECK(bk_tree_total(&nodes, BK_TREE_NONE).of[0] == 0);
    tree_check(&nodes, BK_TREE_NONE);
}

static void typing_makes_one_item_longer(void) {
    bk_tree_nodes nodes = nodes_create();
    uint32_t root = BK_TREE_NONE;
    for (uint32_t step = 0; step < 100; step += 1) {
        TEST_CHECK(insert(&nodes, &root, step * 10U, step * 10U) == BK_TREE_NONE);
    }
    TEST_CHECK(bk_tree_node_at(&nodes, root)->count == 1);
    TEST_CHECK(bk_tree_total(&nodes, root).of[0] == 1000);
}

static void an_old_version_does_not_change(void) {
    bk_tree_nodes nodes = nodes_create();
    uint32_t root = BK_TREE_NONE;
    (void)insert(&nodes, &root, 0, 100);
    const uint32_t old = root;
    bk_tree_retain(&nodes, old);
    (void)insert(&nodes, &root, 5, 200);
    TEST_CHECK(root != old);
    TEST_CHECK(bk_tree_total(&nodes, old).of[0] == 10);
    TEST_CHECK(bk_tree_total(&nodes, root).of[0] == 20);
    TEST_CHECK(bk_tree_node_at(&nodes, root)->count == 3);
}

// The fuzzer found it: an assertion said that a tree never enters next to itself.
static void a_tree_enters_next_to_itself(void) {
    bk_tree_nodes nodes = nodes_create();
    uint32_t root = BK_TREE_NONE;
    (void)insert(&nodes, &root, 0, 100);
    bk_tree_retain(&nodes, root);
    const bk_tree_change change = {.start = bytes(10), .end = bytes(10), .tree = root};
    TEST_CHECK(nodes.count_free >= bk_tree_nodes_needed(&nodes, root, root));
    bk_tree_run removed;
    (void)bk_tree_replace(&nodes, &root, &change, &removed);
    tree_check(&nodes, root);
    TEST_CHECK(bk_tree_total(&nodes, root).of[0] == 20);
}

// With one tree alive, it has every node in use. Items far apart in memory never join.
static void a_count_goes_over_every_node(void) {
    bk_tree_nodes nodes = nodes_create();
    uint32_t root = BK_TREE_NONE;
    TEST_CHECK(bk_tree_count(&nodes, root).nodes == 0);
    for (uint32_t step = 0; step < 600; step += 1) {
        (void)insert(&nodes, &root, (step % 7U) * 10U, 1000U * (step + 1U));
    }
    tree_check(&nodes, root);
    TEST_CHECK(bk_tree_node_at(&nodes, root)->level >= 2);
    const bk_tree_counts counts = bk_tree_count(&nodes, root);
    TEST_CHECK(counts.items == 600);
    TEST_CHECK(counts.leaves < counts.nodes);
    TEST_CHECK(counts.nodes == nodes.count_total - nodes.count_free);
    TEST_CHECK(counts.own == counts.nodes);

    // Another version shares all of them, and a change makes its own copy of one path.
    bk_tree_retain(&nodes, root);
    TEST_CHECK(bk_tree_count(&nodes, root).own == 0);
    (void)insert(&nodes, &root, 35, 1000000);
    const bk_tree_counts after = bk_tree_count(&nodes, root);
    TEST_CHECK(after.own >= bk_tree_node_at(&nodes, root)->level + 1U);
    TEST_CHECK(after.own <= bk_tree_node_at(&nodes, root)->level + 2U);
}

static uint32_t first_leaf(const bk_tree_nodes *nodes, uint32_t root) {
    uint32_t index = root;
    while (bk_tree_node_at(nodes, index)->level > 0)
        index = bk_tree_node_at(nodes, index)->slots[0];
    return index;
}

// A change that does not stay in one leaf copied all the nodes down to that leaf before it knew,
// and what was removed kept the copies (#346).
static void what_is_removed_whole_is_not_copied(void) {
    bk_tree_nodes nodes = nodes_create();
    uint32_t root = BK_TREE_NONE;
    for (uint32_t step = 0; step < 600; step += 1) {
        (void)insert(&nodes, &root, (step % 7U) * 10U, 1000U * (step + 1U));
    }
    const uint32_t old = root;
    TEST_CHECK(bk_tree_node_at(&nodes, old)->level >= 2);
    bk_tree_retain(&nodes, old);
    const bk_tree_change change = {.start = bytes(0), .end = bytes(3005), .tree = BK_TREE_NONE};
    bk_tree_run run;
    const uint32_t removed = bk_tree_replace(&nodes, &root, &change, &run);
    tree_check(&nodes, root);
    tree_check(&nodes, removed);
    TEST_CHECK(bk_tree_total(&nodes, removed).of[0] == 3005);
    TEST_CHECK(first_leaf(&nodes, removed) == first_leaf(&nodes, old));
}

static void find_in_nothing(void) {
    const bk_tree_nodes nodes = nodes_create();
    const bk_tree_goal goal = {.sum = 0, .target = 0, .ends_inside = false};
    (void)bk_tree_find(&nodes, BK_TREE_NONE, &goal);
}

static void change_after_the_end(void) {
    bk_tree_nodes nodes = nodes_create();
    uint32_t root = BK_TREE_NONE;
    (void)insert(&nodes, &root, 0, 100);
    (void)insert(&nodes, &root, 11, 200);
}

static void check_wrong_sum(void) {
    bk_tree_nodes nodes = nodes_create();
    uint32_t root = BK_TREE_NONE;
    for (uint32_t step = 0; step < 40; step += 1) (void)insert(&nodes, &root, 0, step * 20U);
    bk_tree_node_at(&nodes, root)->sums[1][0] += 1;
    tree_check(&nodes, root);
}

static void misuse_stops_the_program(void) {
    TEST_CHECK_ASSERTS(find_in_nothing, "root != BK_TREE_NONE");
    TEST_CHECK_ASSERTS(change_after_the_end, "end <= size");
    TEST_CHECK_ASSERTS(check_wrong_sum, "total.of[sum] == item.sums.of[sum]");
}

int main(void) {
    static const test_case cases[] = {
        TEST_CASE(an_empty_tree_has_no_sums),
        TEST_CASE(typing_makes_one_item_longer),
        TEST_CASE(an_old_version_does_not_change),
        TEST_CASE(a_tree_enters_next_to_itself),
        TEST_CASE(a_count_goes_over_every_node),
        TEST_CASE(what_is_removed_whole_is_not_copied),
        TEST_CASE(random_changes_equal_the_model),
        TEST_CASE(misuse_stops_the_program),
    };
    return test_run(cases, sizeof(cases) / sizeof(cases[0]));
}

#include "base/tree_nodes.h"

#include "base/arena.h"
#include "test.h"

#include <stdalign.h>
#include <stddef.h>
#include <stdint.h>

#define BLOCK_BYTES 65536U

static alignas(BK_ARENA_ALIGNMENT_BYTES_MAX) uint8_t block[BLOCK_BYTES];
static bk_arena arena;

static bk_tree_nodes nodes_create(void) {
    arena = bk_arena_open(block, BLOCK_BYTES);
    bk_tree_nodes nodes = bk_tree_nodes_empty();
    bk_tree_nodes_add(&nodes, &arena, BK_TREE_CHUNK_NODES);
    return nodes;
}

static void item_add(bk_tree_nodes *nodes, uint32_t index, uint32_t slot) {
    bk_tree_node *node = bk_tree_node_at(nodes, index);
    const bk_tree_item item = {.slot = slot, .sums = {.of = {1, 2, 3, 4}}};
    bk_tree_node_count_set(nodes, node, node->count + 1U);
    bk_tree_node_item_set(node, node->count - 1U, &item);
}

static void measuring_touches_nothing(void) {
    bk_arena counted = bk_arena_measure();
    bk_tree_nodes nodes = bk_tree_nodes_empty();
    bk_tree_nodes_add(&nodes, &counted, BK_TREE_CHUNK_NODES);
    TEST_CHECK(nodes.count_total == 0);
    TEST_CHECK(counted.used_bytes >= sizeof(bk_tree_node) * BK_TREE_CHUNK_NODES);
}

static void a_parent_gives_back_its_children(void) {
    bk_tree_nodes nodes = nodes_create();
    const uint32_t child = bk_tree_node_take(&nodes, 0);
    item_add(&nodes, child, 7);
    const uint32_t parent = bk_tree_node_take(&nodes, 1);
    item_add(&nodes, parent, child);

    bk_tree_release(&nodes, parent);
    TEST_CHECK(nodes.count_free == BK_TREE_CHUNK_NODES - 2U);
    bk_tree_nodes_reclaim(&nodes, 1);
    TEST_CHECK(nodes.count_free == BK_TREE_CHUNK_NODES - 1U);
    bk_tree_nodes_reclaim(&nodes, 1);
    TEST_CHECK(nodes.count_free == BK_TREE_CHUNK_NODES);
}

static void owning_a_shared_node_copies_it(void) {
    bk_tree_nodes nodes = nodes_create();
    const uint32_t child = bk_tree_node_take(&nodes, 0);
    item_add(&nodes, child, 7);
    const uint32_t parent = bk_tree_node_take(&nodes, 1);
    item_add(&nodes, parent, child);
    TEST_CHECK(bk_tree_node_own(&nodes, parent) == parent);

    bk_tree_retain(&nodes, parent);
    const uint32_t copy = bk_tree_node_own(&nodes, parent);
    TEST_CHECK(copy != parent);
    TEST_CHECK(bk_tree_node_at(&nodes, parent)->references == 1);
    TEST_CHECK(bk_tree_node_at(&nodes, child)->references == 2);
    const bk_tree_item item = bk_tree_node_item(bk_tree_node_at(&nodes, copy), 0);
    TEST_CHECK(item.slot == child);
    TEST_CHECK(item.sums.of[3] == 4);
}

static void only_leaves_that_are_not_free_have_items(void) {
    bk_tree_nodes nodes = nodes_create();
    const uint32_t child = bk_tree_node_take(&nodes, 0);
    item_add(&nodes, child, 7);
    item_add(&nodes, child, 8);
    const uint32_t parent = bk_tree_node_take(&nodes, 1);
    item_add(&nodes, parent, child);
    TEST_CHECK(nodes.leaf_items == 2);
    bk_tree_retain(&nodes, child);
    const uint32_t copy = bk_tree_node_own(&nodes, child);
    TEST_CHECK(nodes.leaf_items == 4);
    bk_tree_node_empty(&nodes, copy);
    TEST_CHECK(nodes.leaf_items == 2);
    bk_tree_release(&nodes, parent);
    bk_tree_nodes_reclaim(&nodes, 2);
    TEST_CHECK(nodes.leaf_items == 0);
}

static void growing_moves_no_node(void) {
    bk_tree_nodes nodes = nodes_create();
    const uint32_t first = bk_tree_node_take(&nodes, 0);
    const bk_tree_node *before = bk_tree_node_at(&nodes, first);
    const bk_tree_nodes reader = nodes; // What another thread would be looking at.
    bk_tree_nodes_add(&nodes, &arena, BK_TREE_CHUNK_NODES);
    TEST_CHECK(nodes.count_free == (2U * BK_TREE_CHUNK_NODES) - 1U);
    TEST_CHECK(bk_tree_node_at(&nodes, first) == before);
    TEST_CHECK(bk_tree_node_at(&reader, first) == before);
    for (uint32_t step = 0; step < BK_TREE_CHUNK_NODES; step += 1) {
        (void)bk_tree_node_take(&nodes, 0);
    }
    TEST_CHECK(nodes.count_fresh == BK_TREE_CHUNK_NODES + 1U);
}

// What is in use has to be together, next to what the arena gives later.
static void the_last_nodes_are_used_first(void) {
    bk_tree_nodes nodes = nodes_create();
    bk_tree_nodes_add(&nodes, &arena, 3U * BK_TREE_CHUNK_NODES);
    const bk_tree_node *places[4] = {NULL};
    for (uint32_t step = 0; step < 4U * BK_TREE_CHUNK_NODES; step += 1) {
        const bk_tree_node *node = bk_tree_node_at(&nodes, bk_tree_node_take(&nodes, 0));
        if (step % BK_TREE_CHUNK_NODES == 0) places[step / BK_TREE_CHUNK_NODES] = node;
    }
    TEST_CHECK(places[1] > places[2]);
    TEST_CHECK(places[2] > places[3]);
    TEST_CHECK((const void *)nodes.chunks > (const void *)places[1]);
}

// `bk_tree_node_before` and `bk_tree_node_sum` load all of them, also past the last item.
static void every_sum_of_a_node_was_written(void) {
    bk_tree_nodes nodes = nodes_create();
    for (uint32_t turn = 0; turn < 2; turn += 1) { // The second time, the node was used before.
        const uint32_t index = bk_tree_node_take(&nodes, 0);
        const bk_tree_node *node = bk_tree_node_at(&nodes, index);
        for (uint32_t sum = 0; sum < BK_TREE_SUMS; sum += 1) {
            for (uint32_t at = 0; at < BK_TREE_NODE_ITEMS_MAX; at += 1) {
                TEST_CHECK(node->sums[sum][at] == 0);
            }
        }
        item_add(&nodes, index, 7);
        TEST_CHECK(bk_tree_node_sum(node, 3) == 4);
        bk_tree_node_empty(&nodes, index);
    }
}

static void take_too_many(void) {
    bk_tree_nodes nodes = nodes_create();
    for (uint32_t step = 0; step <= BK_TREE_CHUNK_NODES; step += 1) {
        (void)bk_tree_node_take(&nodes, 0);
    }
}

static void release_twice(void) {
    bk_tree_nodes nodes = nodes_create();
    const uint32_t index = bk_tree_node_take(&nodes, 0);
    bk_tree_release(&nodes, index);
    bk_tree_release(&nodes, index);
}

static void misuse_stops_the_program(void) {
    TEST_CHECK_ASSERTS(take_too_many, "count_free > 0");
    TEST_CHECK_ASSERTS(release_twice, "references > 0");
}

int main(void) {
    static const test_case cases[] = {
        TEST_CASE(measuring_touches_nothing),
        TEST_CASE(a_parent_gives_back_its_children),
        TEST_CASE(owning_a_shared_node_copies_it),
        TEST_CASE(only_leaves_that_are_not_free_have_items),
        TEST_CASE(growing_moves_no_node),
        TEST_CASE(the_last_nodes_are_used_first),
        TEST_CASE(every_sum_of_a_node_was_written),
        TEST_CASE(misuse_stops_the_program),
    };
    return test_run(cases, sizeof(cases) / sizeof(cases[0]));
}

#include "base/tree_nodes.h"

#include "base/arena.h"
#include "test.h"

#include <stdalign.h>
#include <stddef.h>
#include <stdint.h>

#define BLOCK_BYTES 65536U

static alignas(BLK_ARENA_ALIGNMENT_BYTES_MAX) uint8_t block[BLOCK_BYTES];
static blk_arena arena;

static blk_tree_nodes nodes_create(void) {
    arena = blk_arena_open(block, BLOCK_BYTES);
    blk_tree_nodes nodes = blk_tree_nodes_empty();
    blk_tree_nodes_add(&nodes, &arena, BLK_TREE_CHUNK_NODES);
    return nodes;
}

static void item_add(blk_tree_node *node, uint32_t slot) {
    const blk_tree_item item = {.slot = slot, .sums = {.of = {1, 2, 3, 4}}};
    node->count += 1;
    blk_tree_node_item_set(node, node->count - 1U, &item);
}

static void measuring_touches_nothing(void) {
    blk_arena counted = blk_arena_measure();
    blk_tree_nodes nodes = blk_tree_nodes_empty();
    blk_tree_nodes_add(&nodes, &counted, BLK_TREE_CHUNK_NODES);
    TEST_CHECK(nodes.count_total == 0);
    TEST_CHECK(counted.used_bytes >= sizeof(blk_tree_node) * BLK_TREE_CHUNK_NODES);
}

static void a_parent_gives_back_its_children(void) {
    blk_tree_nodes nodes = nodes_create();
    const uint32_t child = blk_tree_node_take(&nodes, 0);
    item_add(blk_tree_node_at(&nodes, child), 7);
    const uint32_t parent = blk_tree_node_take(&nodes, 1);
    item_add(blk_tree_node_at(&nodes, parent), child);

    blk_tree_release(&nodes, parent);
    TEST_CHECK(nodes.count_free == BLK_TREE_CHUNK_NODES - 2U);
    blk_tree_nodes_reclaim(&nodes, 1);
    TEST_CHECK(nodes.count_free == BLK_TREE_CHUNK_NODES - 1U);
    blk_tree_nodes_reclaim(&nodes, 1);
    TEST_CHECK(nodes.count_free == BLK_TREE_CHUNK_NODES);
}

static void owning_a_shared_node_copies_it(void) {
    blk_tree_nodes nodes = nodes_create();
    const uint32_t child = blk_tree_node_take(&nodes, 0);
    item_add(blk_tree_node_at(&nodes, child), 7);
    const uint32_t parent = blk_tree_node_take(&nodes, 1);
    item_add(blk_tree_node_at(&nodes, parent), child);
    TEST_CHECK(blk_tree_node_own(&nodes, parent) == parent);

    blk_tree_retain(&nodes, parent);
    const uint32_t copy = blk_tree_node_own(&nodes, parent);
    TEST_CHECK(copy != parent);
    TEST_CHECK(blk_tree_node_at(&nodes, parent)->references == 1);
    TEST_CHECK(blk_tree_node_at(&nodes, child)->references == 2);
    const blk_tree_item item = blk_tree_node_item(blk_tree_node_at(&nodes, copy), 0);
    TEST_CHECK(item.slot == child);
    TEST_CHECK(item.sums.of[3] == 4);
}

static void growing_moves_no_node(void) {
    blk_tree_nodes nodes = nodes_create();
    const uint32_t first = blk_tree_node_take(&nodes, 0);
    const blk_tree_node *before = blk_tree_node_at(&nodes, first);
    const blk_tree_nodes reader = nodes; // What another thread would be looking at.
    blk_tree_nodes_add(&nodes, &arena, BLK_TREE_CHUNK_NODES);
    TEST_CHECK(nodes.count_free == (2U * BLK_TREE_CHUNK_NODES) - 1U);
    TEST_CHECK(blk_tree_node_at(&nodes, first) == before);
    TEST_CHECK(blk_tree_node_at(&reader, first) == before);
    for (uint32_t step = 0; step < BLK_TREE_CHUNK_NODES; step += 1) {
        (void)blk_tree_node_take(&nodes, 0);
    }
    TEST_CHECK(nodes.count_fresh == BLK_TREE_CHUNK_NODES + 1U);
}

// What is in use has to be together, next to what the arena gives later.
static void the_last_nodes_are_used_first(void) {
    blk_tree_nodes nodes = nodes_create();
    blk_tree_nodes_add(&nodes, &arena, 3U * BLK_TREE_CHUNK_NODES);
    const blk_tree_node *places[4] = {NULL};
    for (uint32_t step = 0; step < 4U * BLK_TREE_CHUNK_NODES; step += 1) {
        const blk_tree_node *node = blk_tree_node_at(&nodes, blk_tree_node_take(&nodes, 0));
        if (step % BLK_TREE_CHUNK_NODES == 0) places[step / BLK_TREE_CHUNK_NODES] = node;
    }
    TEST_CHECK(places[1] > places[2]);
    TEST_CHECK(places[2] > places[3]);
    TEST_CHECK((const void *)nodes.chunks > (const void *)places[1]);
}

static void take_too_many(void) {
    blk_tree_nodes nodes = nodes_create();
    for (uint32_t step = 0; step <= BLK_TREE_CHUNK_NODES; step += 1) {
        (void)blk_tree_node_take(&nodes, 0);
    }
}

static void release_twice(void) {
    blk_tree_nodes nodes = nodes_create();
    const uint32_t index = blk_tree_node_take(&nodes, 0);
    blk_tree_release(&nodes, index);
    blk_tree_release(&nodes, index);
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
        TEST_CASE(growing_moves_no_node),
        TEST_CASE(the_last_nodes_are_used_first),
        TEST_CASE(misuse_stops_the_program),
    };
    return test_run(cases, sizeof(cases) / sizeof(cases[0]));
}

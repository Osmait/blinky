#include "base/tree_nodes.h"

#include "base/arena.h"
#include "test.h"

#include <stdalign.h>
#include <stddef.h>
#include <stdint.h>

#define BLOCK_BYTES 65536U

static alignas(ED_ARENA_ALIGNMENT_BYTES_MAX) uint8_t block[BLOCK_BYTES];
static ed_arena arena;

static ed_tree_nodes nodes_create(void) {
    arena = ed_arena_open(block, BLOCK_BYTES);
    ed_tree_nodes nodes = ed_tree_nodes_empty();
    ed_tree_nodes_add(&nodes, &arena, ED_TREE_CHUNK_NODES);
    return nodes;
}

static void item_add(ed_tree_node *node, uint32_t slot) {
    const ed_tree_item item = {.slot = slot, .sums = {.of = {1, 2, 3, 4}}};
    node->count += 1;
    ed_tree_node_item_set(node, node->count - 1U, &item);
}

static void measuring_touches_nothing(void) {
    ed_arena counted = ed_arena_measure();
    ed_tree_nodes nodes = ed_tree_nodes_empty();
    ed_tree_nodes_add(&nodes, &counted, ED_TREE_CHUNK_NODES);
    TEST_CHECK(nodes.count_total == 0);
    TEST_CHECK(counted.used_bytes >= sizeof(ed_tree_node) * ED_TREE_CHUNK_NODES);
}

static void a_parent_gives_back_its_children(void) {
    ed_tree_nodes nodes = nodes_create();
    const uint32_t child = ed_tree_node_take(&nodes, 0);
    item_add(ed_tree_node_at(&nodes, child), 7);
    const uint32_t parent = ed_tree_node_take(&nodes, 1);
    item_add(ed_tree_node_at(&nodes, parent), child);

    ed_tree_release(&nodes, parent);
    TEST_CHECK(nodes.count_free == ED_TREE_CHUNK_NODES - 2U);
    ed_tree_nodes_reclaim(&nodes, 1);
    TEST_CHECK(nodes.count_free == ED_TREE_CHUNK_NODES - 1U);
    ed_tree_nodes_reclaim(&nodes, 1);
    TEST_CHECK(nodes.count_free == ED_TREE_CHUNK_NODES);
}

static void owning_a_shared_node_copies_it(void) {
    ed_tree_nodes nodes = nodes_create();
    const uint32_t child = ed_tree_node_take(&nodes, 0);
    item_add(ed_tree_node_at(&nodes, child), 7);
    const uint32_t parent = ed_tree_node_take(&nodes, 1);
    item_add(ed_tree_node_at(&nodes, parent), child);
    TEST_CHECK(ed_tree_node_own(&nodes, parent) == parent);

    ed_tree_retain(&nodes, parent);
    const uint32_t copy = ed_tree_node_own(&nodes, parent);
    TEST_CHECK(copy != parent);
    TEST_CHECK(ed_tree_node_at(&nodes, parent)->references == 1);
    TEST_CHECK(ed_tree_node_at(&nodes, child)->references == 2);
    const ed_tree_item item = ed_tree_node_item(ed_tree_node_at(&nodes, copy), 0);
    TEST_CHECK(item.slot == child);
    TEST_CHECK(item.sums.of[3] == 4);
}

static void growing_moves_no_node(void) {
    ed_tree_nodes nodes = nodes_create();
    const uint32_t first = ed_tree_node_take(&nodes, 0);
    const ed_tree_node *before = ed_tree_node_at(&nodes, first);
    const ed_tree_nodes reader = nodes; // What another thread would be looking at.
    ed_tree_nodes_add(&nodes, &arena, ED_TREE_CHUNK_NODES);
    TEST_CHECK(nodes.count_free == (2U * ED_TREE_CHUNK_NODES) - 1U);
    TEST_CHECK(ed_tree_node_at(&nodes, first) == before);
    TEST_CHECK(ed_tree_node_at(&reader, first) == before);
    for (uint32_t step = 0; step < ED_TREE_CHUNK_NODES; step += 1) {
        (void)ed_tree_node_take(&nodes, 0);
    }
    TEST_CHECK(nodes.count_fresh == ED_TREE_CHUNK_NODES + 1U);
}

// What is in use has to be together, next to what the arena gives later.
static void the_last_nodes_are_used_first(void) {
    ed_tree_nodes nodes = nodes_create();
    ed_tree_nodes_add(&nodes, &arena, 3U * ED_TREE_CHUNK_NODES);
    const ed_tree_node *places[4] = {NULL};
    for (uint32_t step = 0; step < 4U * ED_TREE_CHUNK_NODES; step += 1) {
        const ed_tree_node *node = ed_tree_node_at(&nodes, ed_tree_node_take(&nodes, 0));
        if (step % ED_TREE_CHUNK_NODES == 0) places[step / ED_TREE_CHUNK_NODES] = node;
    }
    TEST_CHECK(places[1] > places[2]);
    TEST_CHECK(places[2] > places[3]);
    TEST_CHECK((const void *)nodes.chunks > (const void *)places[1]);
}

static void take_too_many(void) {
    ed_tree_nodes nodes = nodes_create();
    for (uint32_t step = 0; step <= ED_TREE_CHUNK_NODES; step += 1) {
        (void)ed_tree_node_take(&nodes, 0);
    }
}

static void release_twice(void) {
    ed_tree_nodes nodes = nodes_create();
    const uint32_t index = ed_tree_node_take(&nodes, 0);
    ed_tree_release(&nodes, index);
    ed_tree_release(&nodes, index);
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

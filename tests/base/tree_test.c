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

static alignas(ED_ARENA_ALIGNMENT_BYTES_MAX) uint8_t block[BLOCK_BYTES];

static ed_tree_nodes nodes_create(void) {
    ed_arena arena = ed_arena_open(block, BLOCK_BYTES);
    ed_tree_nodes nodes = ed_tree_nodes_empty();
    ed_tree_nodes_add(&nodes, &arena, 2U * ED_TREE_CHUNK_NODES);
    return nodes;
}

static ed_tree_sums bytes(uint32_t count) {
    return (ed_tree_sums){.of = {count, 0, count, count}};
}

static uint32_t insert(ed_tree_nodes *nodes, uint32_t *root, uint32_t place, uint32_t slot) {
    const ed_tree_item item = {.slot = slot, .sums = bytes(10)};
    const ed_tree_change change = {
        .start = bytes(place), .end = bytes(place), .item = &item, .tree = ED_TREE_NONE};
    ed_tree_run removed;
    return ed_tree_replace(nodes, root, &change, &removed);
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
    const ed_tree_nodes nodes = nodes_create();
    TEST_CHECK(ed_tree_total(&nodes, ED_TREE_NONE).of[0] == 0);
    ed_tree_check(&nodes, ED_TREE_NONE);
}

static void typing_makes_one_item_longer(void) {
    ed_tree_nodes nodes = nodes_create();
    uint32_t root = ED_TREE_NONE;
    for (uint32_t step = 0; step < 100; step += 1) {
        TEST_CHECK(insert(&nodes, &root, step * 10U, step * 10U) == ED_TREE_NONE);
    }
    TEST_CHECK(ed_tree_node_at(&nodes, root)->count == 1);
    TEST_CHECK(ed_tree_total(&nodes, root).of[0] == 1000);
}

static void an_old_version_does_not_change(void) {
    ed_tree_nodes nodes = nodes_create();
    uint32_t root = ED_TREE_NONE;
    (void)insert(&nodes, &root, 0, 100);
    const uint32_t old = root;
    ed_tree_retain(&nodes, old);
    (void)insert(&nodes, &root, 5, 200);
    TEST_CHECK(root != old);
    TEST_CHECK(ed_tree_total(&nodes, old).of[0] == 10);
    TEST_CHECK(ed_tree_total(&nodes, root).of[0] == 20);
    TEST_CHECK(ed_tree_node_at(&nodes, root)->count == 3);
}

// The fuzzer found it: an assertion said that a tree never enters next to itself.
static void a_tree_enters_next_to_itself(void) {
    ed_tree_nodes nodes = nodes_create();
    uint32_t root = ED_TREE_NONE;
    (void)insert(&nodes, &root, 0, 100);
    ed_tree_retain(&nodes, root);
    const ed_tree_change change = {.start = bytes(10), .end = bytes(10), .tree = root};
    TEST_CHECK(nodes.count_free >= ed_tree_nodes_needed(&nodes, root, root));
    ed_tree_run removed;
    (void)ed_tree_replace(&nodes, &root, &change, &removed);
    ed_tree_check(&nodes, root);
    TEST_CHECK(ed_tree_total(&nodes, root).of[0] == 20);
}

static void find_in_nothing(void) {
    const ed_tree_nodes nodes = nodes_create();
    const ed_tree_goal goal = {.sum = 0, .target = 0, .ends_inside = false};
    (void)ed_tree_find(&nodes, ED_TREE_NONE, &goal);
}

static void change_after_the_end(void) {
    ed_tree_nodes nodes = nodes_create();
    uint32_t root = ED_TREE_NONE;
    (void)insert(&nodes, &root, 0, 100);
    (void)insert(&nodes, &root, 11, 200);
}

static void check_wrong_sum(void) {
    ed_tree_nodes nodes = nodes_create();
    uint32_t root = ED_TREE_NONE;
    for (uint32_t step = 0; step < 40; step += 1) (void)insert(&nodes, &root, 0, step * 20U);
    ed_tree_node_at(&nodes, root)->sums[1][0] += 1;
    ed_tree_check(&nodes, root);
}

static void misuse_stops_the_program(void) {
    TEST_CHECK_ASSERTS(find_in_nothing, "root != ED_TREE_NONE");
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

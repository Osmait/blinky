#include "base/tree_nodes.h"

#include "base/arena.h"
#include "base/assert.h"
#include "base/memory.h"

#include <stdalign.h>
#include <stddef.h>
#include <stdint.h>

// Anyone may look at the first fields of a free node, but not at its items.
#define NODE_HEADER_BYTES offsetof(blk_tree_node, slots)
#define NODE_ITEMS_BYTES (sizeof(blk_tree_node) - NODE_HEADER_BYTES)
#define NODES_COUNT_MAX (UINT32_MAX - BLK_TREE_CHUNK_NODES)
#define NODE_LANES 4U

typedef uint32_t node_lanes __attribute__((vector_size(NODE_LANES * sizeof(uint32_t))));

_Static_assert(BLK_TREE_NODE_ITEMS_MAX % NODE_LANES == 0, "the items of a node fill its vectors");

// From `BLK_TREE_NODE_ITEMS_MAX - at` on, there are `at` lanes that stay, and the rest go.
#define NODE_MASK_8                                                                                \
    UINT32_MAX, UINT32_MAX, UINT32_MAX, UINT32_MAX, UINT32_MAX, UINT32_MAX, UINT32_MAX, UINT32_MAX
static const uint32_t node_masks[2U * BLK_TREE_NODE_ITEMS_MAX] = {
    NODE_MASK_8, NODE_MASK_8, NODE_MASK_8};
_Static_assert(BLK_TREE_NODE_ITEMS_MAX == 24, "the first half of the mask has every bit on");

_Static_assert(sizeof(blk_tree_item) == 20, "an item has no padding");
_Static_assert(sizeof(blk_tree_node) == 16U + (BLK_TREE_NODE_ITEMS_MAX * 20U), "nor has a node");

blk_tree_nodes blk_tree_nodes_empty(void) {
    return (blk_tree_nodes){.free_first = BLK_TREE_NONE, .pending_first = BLK_TREE_NONE};
}

void blk_tree_nodes_add(blk_tree_nodes *nodes, blk_arena *arena, uint32_t count) {
    BLK_ASSERT(nodes != NULL);
    BLK_ASSERT(count > 0);
    BLK_ASSERT(count % BLK_TREE_CHUNK_NODES == 0);
    BLK_ASSERT(count <= NODES_COUNT_MAX - nodes->count_total);
    const uint32_t chunks_old = nodes->count_total / BLK_TREE_CHUNK_NODES;
    const uint32_t chunks_new = count / BLK_TREE_CHUNK_NODES;
    const uint64_t table_bytes = (uint64_t)sizeof(blk_tree_node *) * (chunks_old + chunks_new);
    const uint64_t nodes_bytes = (uint64_t)sizeof(blk_tree_node) * count;
    // The table goes after the nodes, and the last nodes are used first. So what is used is next to
    // what the arena gives later, and few pages are half empty: Linux may give them 2 MiB each.
    blk_tree_node *items = blk_arena_take(arena, nodes_bytes, BLK_ARENA_ALIGNMENT_BYTES_MAX);
    blk_tree_node **table = blk_arena_take(arena, table_bytes, alignof(blk_tree_node *));
    if (blk_arena_is_measuring(arena)) return;

    for (uint32_t index = 0; index < chunks_old; index += 1) table[index] = nodes->chunks[index];
    for (uint32_t index = 0; index < chunks_new; index += 1) {
        const uint32_t from_end = chunks_new - 1U - index;
        table[chunks_old + index] = &items[(size_t)from_end * BLK_TREE_CHUNK_NODES];
    }
    nodes->chunks = table;
    nodes->count_total += count;
    nodes->count_free += count;
    // Nobody writes in them until they are used, so the system does not give their pages yet.
    blk_memory_forbid(items, nodes_bytes);
}

blk_tree_node *blk_tree_node_at(const blk_tree_nodes *nodes, uint32_t index) {
    BLK_ASSERT(index < nodes->count_fresh);
    BLK_ASSERT(nodes->count_fresh <= nodes->count_total);
    return &nodes->chunks[index / BLK_TREE_CHUNK_NODES][index % BLK_TREE_CHUNK_NODES];
}

uint32_t blk_tree_node_take(blk_tree_nodes *nodes, uint32_t level) {
    BLK_ASSERT(nodes->count_free > 0);
    BLK_ASSERT(level <= UINT16_MAX);
    uint32_t index = nodes->free_first;
    blk_tree_node *node = NULL;
    if (index == BLK_TREE_NONE) {
        BLK_ASSERT(nodes->count_fresh < nodes->count_total);
        index = nodes->count_fresh;
        nodes->count_fresh += 1;
        node = blk_tree_node_at(nodes, index);
    } else {
        node = blk_tree_node_at(nodes, index);
        BLK_ASSERT(node->references == 0);
        nodes->free_first = node->next;
    }
    blk_memory_allow(node, sizeof(*node));
    blk_memory_undefined(node, sizeof(*node));
    node->references = 1;
    node->next = BLK_TREE_NONE;
    node->count = 0;
    node->level = (uint16_t)level;
    nodes->count_free -= 1;
    return index;
}

static void node_make_free(blk_tree_nodes *nodes, uint32_t index) {
    blk_tree_node *node = blk_tree_node_at(nodes, index);
    BLK_ASSERT(node->references == 0);
    BLK_ASSERT(nodes->count_free < nodes->count_total);
    node->next = nodes->free_first;
    nodes->free_first = index;
    nodes->count_free += 1;
    blk_memory_forbid(node->slots, NODE_ITEMS_BYTES);
}

void blk_tree_retain(blk_tree_nodes *nodes, uint32_t index) {
    if (index == BLK_TREE_NONE) return;
    blk_tree_node *node = blk_tree_node_at(nodes, index);
    BLK_ASSERT(node->references > 0);
    BLK_ASSERT(node->references < UINT32_MAX);
    node->references += 1;
}

void blk_tree_release(blk_tree_nodes *nodes, uint32_t index) {
    if (index == BLK_TREE_NONE) return;
    blk_tree_node *node = blk_tree_node_at(nodes, index);
    BLK_ASSERT(node->references > 0);
    node->references -= 1;
    if (node->references > 0) return;
    node->next = nodes->pending_first;
    nodes->pending_first = index;
}

void blk_tree_nodes_reclaim(blk_tree_nodes *nodes, uint32_t steps) {
    BLK_ASSERT(steps > 0);
    BLK_ASSERT(nodes->count_free <= nodes->count_total);
    for (uint32_t step = 0; step < steps && nodes->pending_first != BLK_TREE_NONE; step += 1) {
        const uint32_t index = nodes->pending_first;
        const blk_tree_node *node = blk_tree_node_at(nodes, index);
        BLK_ASSERT(node->references == 0);
        nodes->pending_first = node->next;
        const uint32_t children = node->level > 0 ? node->count : 0;
        for (uint32_t at = 0; at < children; at += 1) blk_tree_release(nodes, node->slots[at]);
        node_make_free(nodes, index);
    }
}

static void node_retain_children(blk_tree_nodes *nodes, const blk_tree_node *node) {
    BLK_ASSERT(node->references > 0);
    BLK_ASSERT(node->count <= BLK_TREE_NODE_ITEMS_MAX);
    if (node->level == 0) return;
    for (uint32_t at = 0; at < node->count; at += 1) blk_tree_retain(nodes, node->slots[at]);
}

uint32_t blk_tree_node_own(blk_tree_nodes *nodes, uint32_t index) {
    blk_tree_node *node = blk_tree_node_at(nodes, index);
    BLK_ASSERT(node->references > 0);
    if (node->references == 1) return index;
    const uint32_t copy_index = blk_tree_node_take(nodes, node->level);
    BLK_ASSERT(copy_index != index);
    blk_tree_node *copy = blk_tree_node_at(nodes, copy_index);
    BLK_ASSERT(copy->level == node->level);
    copy->count = node->count;
    for (uint32_t at = 0; at < node->count; at += 1) {
        const blk_tree_item item = blk_tree_node_item(node, at);
        blk_tree_node_item_set(copy, at, &item);
    }
    node->references -= 1;
    node_retain_children(nodes, node);
    return copy_index;
}

void blk_tree_node_empty(blk_tree_nodes *nodes, uint32_t index) {
    blk_tree_node *node = blk_tree_node_at(nodes, index);
    BLK_ASSERT(node->references > 0);
    BLK_ASSERT(node->count <= BLK_TREE_NODE_ITEMS_MAX);
    node->references -= 1;
    if (node->references == 0) {
        node_make_free(nodes, index);
    } else {
        node_retain_children(nodes, node);
    }
}

blk_tree_item blk_tree_node_item(const blk_tree_node *node, uint32_t at) {
    BLK_ASSERT(at < node->count);
    BLK_ASSERT(node->count <= BLK_TREE_NODE_ITEMS_MAX);
    blk_tree_item item = {.slot = node->slots[at]};
    for (uint32_t sum = 0; sum < BLK_TREE_SUMS; sum += 1) item.sums.of[sum] = node->sums[sum][at];
    return item;
}

void blk_tree_node_item_set(blk_tree_node *node, uint32_t at, const blk_tree_item *item) {
    BLK_ASSERT(at < BLK_TREE_NODE_ITEMS_MAX);
    BLK_ASSERT(item->sums.of[0] > 0);
    node->slots[at] = item->slot;
    for (uint32_t sum = 0; sum < BLK_TREE_SUMS; sum += 1) node->sums[sum][at] = item->sums.of[sum];
}

static inline node_lanes node_load(const uint32_t *from) {
    node_lanes loaded;
    __builtin_memcpy(&loaded, from, sizeof(loaded));
    return loaded;
}

// A key adds up the items of about 20 nodes, and it is a third of its time. So the four sums go
// together, and each vector is one of them until the end.
blk_tree_sums blk_tree_node_before(const blk_tree_node *node, uint32_t at) {
    _Static_assert(BLK_TREE_SUMS == NODE_LANES, "each sum ends in its lane");
    BLK_ASSERT(at <= node->count);
    BLK_ASSERT(node->count <= BLK_TREE_NODE_ITEMS_MAX);
    const uint32_t *masks = &node_masks[BLK_TREE_NODE_ITEMS_MAX - at];
    node_lanes first = {0};
    node_lanes second = {0};
    node_lanes third = {0};
    node_lanes fourth = {0};
    // Nobody wrote the items after the last one. The mask leaves them out.
    for (uint32_t lane = 0; lane < BLK_TREE_NODE_ITEMS_MAX; lane += NODE_LANES) {
        const node_lanes mask = node_load(&masks[lane]);
        first += node_load(&node->sums[0][lane]) & mask;
        second += node_load(&node->sums[1][lane]) & mask;
        third += node_load(&node->sums[2][lane]) & mask;
        fourth += node_load(&node->sums[3][lane]) & mask;
    }
    const node_lanes low = __builtin_shufflevector(first, second, 0, 4, 1, 5) +
                           __builtin_shufflevector(first, second, 2, 6, 3, 7);
    const node_lanes high = __builtin_shufflevector(third, fourth, 0, 4, 1, 5) +
                            __builtin_shufflevector(third, fourth, 2, 6, 3, 7);
    const node_lanes added = __builtin_shufflevector(low, high, 0, 1, 4, 5) +
                             __builtin_shufflevector(low, high, 2, 3, 6, 7);
    blk_tree_sums before;
    __builtin_memcpy(&before, &added, sizeof(before));
    return before;
}

blk_tree_sums blk_tree_node_total(const blk_tree_node *node) {
    BLK_ASSERT(node->count > 0);
    const blk_tree_sums total = blk_tree_node_before(node, node->count);
    BLK_ASSERT(total.of[0] > 0);
    return total;
}

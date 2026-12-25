#include "base/tree_nodes.h"

#include "base/arena.h"
#include "base/assert.h"
#include "base/memory.h"

#include <stdalign.h>
#include <stddef.h>
#include <stdint.h>

// Anyone may look at the first fields of a free node, but not at its items.
#define NODE_HEADER_BYTES offsetof(bk_tree_node, slots)
#define NODE_ITEMS_BYTES (sizeof(bk_tree_node) - NODE_HEADER_BYTES)
#define NODES_COUNT_MAX (UINT32_MAX - BK_TREE_CHUNK_NODES)
#define NODE_LANES 4U

typedef uint32_t node_lanes __attribute__((vector_size(NODE_LANES * sizeof(uint32_t))));

_Static_assert(BK_TREE_NODE_ITEMS_MAX % NODE_LANES == 0, "the items of a node fill its vectors");

// From `BK_TREE_NODE_ITEMS_MAX - at` on, there are `at` lanes that stay, and the rest go.
#define NODE_MASK_8                                                                                \
    UINT32_MAX, UINT32_MAX, UINT32_MAX, UINT32_MAX, UINT32_MAX, UINT32_MAX, UINT32_MAX, UINT32_MAX
static const uint32_t node_masks[2U * BK_TREE_NODE_ITEMS_MAX] = {
    NODE_MASK_8, NODE_MASK_8, NODE_MASK_8};
_Static_assert(BK_TREE_NODE_ITEMS_MAX == 24, "the first half of the mask has every bit on");

_Static_assert(sizeof(bk_tree_item) == 20, "an item has no padding");
_Static_assert(sizeof(bk_tree_node) == 16U + (BK_TREE_NODE_ITEMS_MAX * 20U), "nor has a node");

bk_tree_nodes bk_tree_nodes_empty(void) {
    return (bk_tree_nodes){.free_first = BK_TREE_NONE, .pending_first = BK_TREE_NONE};
}

void bk_tree_nodes_add(bk_tree_nodes *nodes, bk_arena *arena, uint32_t count) {
    BK_ASSERT(nodes != NULL);
    BK_ASSERT(count > 0);
    BK_ASSERT(count % BK_TREE_CHUNK_NODES == 0);
    BK_ASSERT(count <= NODES_COUNT_MAX - nodes->count_total);
    const uint32_t chunks_old = nodes->count_total / BK_TREE_CHUNK_NODES;
    const uint32_t chunks_new = count / BK_TREE_CHUNK_NODES;
    const uint64_t table_bytes = (uint64_t)sizeof(bk_tree_node *) * (chunks_old + chunks_new);
    const uint64_t nodes_bytes = (uint64_t)sizeof(bk_tree_node) * count;
    // The table goes after the nodes, and the last nodes are used first. So what is used is next to
    // what the arena gives later, and few pages are half empty: Linux may give them 2 MiB each.
    bk_tree_node *items = bk_arena_take(arena, nodes_bytes, BK_ARENA_ALIGNMENT_BYTES_MAX);
    bk_tree_node **table = bk_arena_take(arena, table_bytes, alignof(bk_tree_node *));
    if (bk_arena_is_measuring(arena)) return;

    for (uint32_t index = 0; index < chunks_old; index += 1) table[index] = nodes->chunks[index];
    for (uint32_t index = 0; index < chunks_new; index += 1) {
        const uint32_t from_end = chunks_new - 1U - index;
        table[chunks_old + index] = &items[(size_t)from_end * BK_TREE_CHUNK_NODES];
    }
    nodes->chunks = table;
    nodes->count_total += count;
    nodes->count_free += count;
    // Nobody writes in them until they are used, so the system does not give their pages yet.
    bk_memory_forbid(items, nodes_bytes);
}

bk_tree_node *bk_tree_node_at(const bk_tree_nodes *nodes, uint32_t index) {
    BK_ASSERT(index < nodes->count_fresh);
    BK_ASSERT(nodes->count_fresh <= nodes->count_total);
    return &nodes->chunks[index / BK_TREE_CHUNK_NODES][index % BK_TREE_CHUNK_NODES];
}

uint32_t bk_tree_node_take(bk_tree_nodes *nodes, uint32_t level) {
    BK_ASSERT(nodes->count_free > 0);
    BK_ASSERT(level <= UINT16_MAX);
    uint32_t index = nodes->free_first;
    bk_tree_node *node = NULL;
    if (index == BK_TREE_NONE) {
        BK_ASSERT(nodes->count_fresh < nodes->count_total);
        index = nodes->count_fresh;
        nodes->count_fresh += 1;
        node = bk_tree_node_at(nodes, index);
    } else {
        node = bk_tree_node_at(nodes, index);
        BK_ASSERT(node->references == 0);
        nodes->free_first = node->next;
    }
    bk_memory_allow(node, sizeof(*node));
    bk_memory_undefined(node, sizeof(*node));
    // The sums of a node are added in vectors, which also load the items that it does not have.
    bk_memory_zero(node->sums, sizeof(node->sums));
    node->references = 1;
    node->next = BK_TREE_NONE;
    node->count = 0;
    node->level = (uint16_t)level;
    nodes->count_free -= 1;
    return index;
}

void bk_tree_node_count_set(bk_tree_nodes *nodes, bk_tree_node *node, uint32_t count) {
    BK_ASSERT(count <= BK_TREE_NODE_ITEMS_MAX);
    if (node->level == 0) {
        BK_ASSERT(nodes->leaf_items >= node->count);
        nodes->leaf_items = nodes->leaf_items - node->count + count;
    }
    node->count = (uint16_t)count;
}

static void node_make_free(bk_tree_nodes *nodes, uint32_t index) {
    bk_tree_node *node = bk_tree_node_at(nodes, index);
    BK_ASSERT(node->references == 0);
    BK_ASSERT(nodes->count_free < nodes->count_total);
    bk_tree_node_count_set(nodes, node, 0);
    node->next = nodes->free_first;
    nodes->free_first = index;
    nodes->count_free += 1;
    bk_memory_forbid(node->slots, NODE_ITEMS_BYTES);
}

void bk_tree_retain(bk_tree_nodes *nodes, uint32_t index) {
    if (index == BK_TREE_NONE) return;
    bk_tree_node *node = bk_tree_node_at(nodes, index);
    BK_ASSERT(node->references > 0);
    BK_ASSERT(node->references < UINT32_MAX);
    node->references += 1;
}

void bk_tree_release(bk_tree_nodes *nodes, uint32_t index) {
    if (index == BK_TREE_NONE) return;
    bk_tree_node *node = bk_tree_node_at(nodes, index);
    BK_ASSERT(node->references > 0);
    node->references -= 1;
    if (node->references > 0) return;
    node->next = nodes->pending_first;
    nodes->pending_first = index;
}

void bk_tree_nodes_reclaim(bk_tree_nodes *nodes, uint32_t steps) {
    BK_ASSERT(steps > 0);
    BK_ASSERT(nodes->count_free <= nodes->count_total);
    for (uint32_t step = 0; step < steps && nodes->pending_first != BK_TREE_NONE; step += 1) {
        const uint32_t index = nodes->pending_first;
        const bk_tree_node *node = bk_tree_node_at(nodes, index);
        BK_ASSERT(node->references == 0);
        nodes->pending_first = node->next;
        const uint32_t children = node->level > 0 ? node->count : 0;
        for (uint32_t at = 0; at < children; at += 1) bk_tree_release(nodes, node->slots[at]);
        node_make_free(nodes, index);
    }
}

static void node_retain_children(bk_tree_nodes *nodes, const bk_tree_node *node) {
    BK_ASSERT(node->references > 0);
    BK_ASSERT(node->count <= BK_TREE_NODE_ITEMS_MAX);
    if (node->level == 0) return;
    for (uint32_t at = 0; at < node->count; at += 1) bk_tree_retain(nodes, node->slots[at]);
}

uint32_t bk_tree_node_own(bk_tree_nodes *nodes, uint32_t index) {
    bk_tree_node *node = bk_tree_node_at(nodes, index);
    BK_ASSERT(node->references > 0);
    if (node->references == 1) return index;
    const uint32_t copy_index = bk_tree_node_take(nodes, node->level);
    BK_ASSERT(copy_index != index);
    bk_tree_node *copy = bk_tree_node_at(nodes, copy_index);
    BK_ASSERT(copy->level == node->level);
    bk_tree_node_count_set(nodes, copy, node->count);
    for (uint32_t at = 0; at < node->count; at += 1) {
        const bk_tree_item item = bk_tree_node_item(node, at);
        bk_tree_node_item_set(copy, at, &item);
    }
    node->references -= 1;
    node_retain_children(nodes, node);
    return copy_index;
}

void bk_tree_node_empty(bk_tree_nodes *nodes, uint32_t index) {
    bk_tree_node *node = bk_tree_node_at(nodes, index);
    BK_ASSERT(node->references > 0);
    BK_ASSERT(node->count <= BK_TREE_NODE_ITEMS_MAX);
    node->references -= 1;
    if (node->references == 0) {
        node_make_free(nodes, index);
    } else {
        node_retain_children(nodes, node);
    }
}

bk_tree_item bk_tree_node_item(const bk_tree_node *node, uint32_t at) {
    BK_ASSERT(at < node->count);
    BK_ASSERT(node->count <= BK_TREE_NODE_ITEMS_MAX);
    bk_tree_item item = {.slot = node->slots[at]};
    for (uint32_t sum = 0; sum < BK_TREE_SUMS; sum += 1) item.sums.of[sum] = node->sums[sum][at];
    return item;
}

void bk_tree_node_item_set(bk_tree_node *node, uint32_t at, const bk_tree_item *item) {
    BK_ASSERT(at < BK_TREE_NODE_ITEMS_MAX);
    BK_ASSERT(item->sums.of[0] > 0);
    node->slots[at] = item->slot;
    for (uint32_t sum = 0; sum < BK_TREE_SUMS; sum += 1) node->sums[sum][at] = item->sums.of[sum];
}

static inline node_lanes node_load(const uint32_t *from) {
    node_lanes loaded;
    __builtin_memcpy(&loaded, from, sizeof(loaded));
    return loaded;
}

// A key adds up the items of about 20 nodes, and it is a third of its time. So the four sums go
// together, and each vector is one of them until the end.
bk_tree_sums bk_tree_node_before(const bk_tree_node *node, uint32_t at) {
    _Static_assert(BK_TREE_SUMS == NODE_LANES, "each sum ends in its lane");
    BK_ASSERT(at <= node->count);
    BK_ASSERT(node->count <= BK_TREE_NODE_ITEMS_MAX);
    const uint32_t *masks = &node_masks[BK_TREE_NODE_ITEMS_MAX - at];
    node_lanes first = {0};
    node_lanes second = {0};
    node_lanes third = {0};
    node_lanes fourth = {0};
    // After the last item there are zeros, or what was there before. The mask leaves them out.
    for (uint32_t lane = 0; lane < BK_TREE_NODE_ITEMS_MAX; lane += NODE_LANES) {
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
    bk_tree_sums before;
    __builtin_memcpy(&before, &added, sizeof(before));
    return before;
}

bk_tree_sums bk_tree_node_total(const bk_tree_node *node) {
    BK_ASSERT(node->count > 0);
    const bk_tree_sums total = bk_tree_node_before(node, node->count);
    BK_ASSERT(total.of[0] > 0);
    return total;
}

uint32_t bk_tree_node_sum(const bk_tree_node *node, uint32_t sum) {
    BK_ASSERT(node->count <= BK_TREE_NODE_ITEMS_MAX);
    BK_ASSERT(sum < BK_TREE_SUMS);
    const uint32_t *masks = &node_masks[BK_TREE_NODE_ITEMS_MAX - node->count];
    node_lanes added = {0};
    for (uint32_t lane = 0; lane < BK_TREE_NODE_ITEMS_MAX; lane += NODE_LANES) {
        added += node_load(&node->sums[sum][lane]) & node_load(&masks[lane]);
    }
    return added[0] + added[1] + added[2] + added[3];
}

uint32_t bk_tree_node_size(const bk_tree_node *node) {
    BK_ASSERT(node->count > 0);
    const uint32_t size = bk_tree_node_sum(node, 0);
    BK_ASSERT(size > 0);
    return size;
}

#include "base/tree_nodes.h"

#include "base/arena.h"
#include "base/assert.h"
#include "base/memory.h"

#include <stdalign.h>
#include <stddef.h>
#include <stdint.h>

// Anyone may look at the first fields of a free node, but not at its items.
#define NODE_HEADER_BYTES offsetof(ed_tree_node, slots)
#define NODE_ITEMS_BYTES (sizeof(ed_tree_node) - NODE_HEADER_BYTES)
#define NODES_COUNT_MAX (UINT32_MAX - ED_TREE_CHUNK_NODES)
#define NODE_LANES 4U

typedef uint32_t node_lanes __attribute__((vector_size(NODE_LANES * sizeof(uint32_t))));

_Static_assert(ED_TREE_NODE_ITEMS_MAX % NODE_LANES == 0, "the items of a node fill its vectors");

// From `ED_TREE_NODE_ITEMS_MAX - at` on, there are `at` lanes that stay, and the rest go.
#define NODE_MASK_8                                                                                \
    UINT32_MAX, UINT32_MAX, UINT32_MAX, UINT32_MAX, UINT32_MAX, UINT32_MAX, UINT32_MAX, UINT32_MAX
static const uint32_t node_masks[2U * ED_TREE_NODE_ITEMS_MAX] = {
    NODE_MASK_8, NODE_MASK_8, NODE_MASK_8};
_Static_assert(ED_TREE_NODE_ITEMS_MAX == 24, "the first half of the mask has every bit on");

_Static_assert(sizeof(ed_tree_item) == 20, "an item has no padding");
_Static_assert(sizeof(ed_tree_node) == 16U + (ED_TREE_NODE_ITEMS_MAX * 20U), "nor has a node");

ed_tree_nodes ed_tree_nodes_empty(void) {
    return (ed_tree_nodes){.free_first = ED_TREE_NONE, .pending_first = ED_TREE_NONE};
}

void ed_tree_nodes_add(ed_tree_nodes *nodes, ed_arena *arena, uint32_t count) {
    ED_ASSERT(nodes != NULL);
    ED_ASSERT(count > 0);
    ED_ASSERT(count % ED_TREE_CHUNK_NODES == 0);
    ED_ASSERT(count <= NODES_COUNT_MAX - nodes->count_total);
    const uint32_t chunks_old = nodes->count_total / ED_TREE_CHUNK_NODES;
    const uint32_t chunks_new = count / ED_TREE_CHUNK_NODES;
    const uint64_t table_bytes = (uint64_t)sizeof(ed_tree_node *) * (chunks_old + chunks_new);
    const uint64_t nodes_bytes = (uint64_t)sizeof(ed_tree_node) * count;
    // The table goes after the nodes, and the last nodes are used first. So what is used is next to
    // what the arena gives later, and few pages are half empty: Linux may give them 2 MiB each.
    ed_tree_node *items = ed_arena_take(arena, nodes_bytes, ED_ARENA_ALIGNMENT_BYTES_MAX);
    ed_tree_node **table = ed_arena_take(arena, table_bytes, alignof(ed_tree_node *));
    if (ed_arena_is_measuring(arena)) return;

    for (uint32_t index = 0; index < chunks_old; index += 1) table[index] = nodes->chunks[index];
    for (uint32_t index = 0; index < chunks_new; index += 1) {
        const uint32_t from_end = chunks_new - 1U - index;
        table[chunks_old + index] = &items[(size_t)from_end * ED_TREE_CHUNK_NODES];
    }
    nodes->chunks = table;
    nodes->count_total += count;
    nodes->count_free += count;
    // Nobody writes in them until they are used, so the system does not give their pages yet.
    ed_memory_forbid(items, nodes_bytes);
}

ed_tree_node *ed_tree_node_at(const ed_tree_nodes *nodes, uint32_t index) {
    ED_ASSERT(index < nodes->count_fresh);
    ED_ASSERT(nodes->count_fresh <= nodes->count_total);
    return &nodes->chunks[index / ED_TREE_CHUNK_NODES][index % ED_TREE_CHUNK_NODES];
}

uint32_t ed_tree_node_take(ed_tree_nodes *nodes, uint32_t level) {
    ED_ASSERT(nodes->count_free > 0);
    ED_ASSERT(level <= UINT16_MAX);
    uint32_t index = nodes->free_first;
    ed_tree_node *node = NULL;
    if (index == ED_TREE_NONE) {
        ED_ASSERT(nodes->count_fresh < nodes->count_total);
        index = nodes->count_fresh;
        nodes->count_fresh += 1;
        node = ed_tree_node_at(nodes, index);
    } else {
        node = ed_tree_node_at(nodes, index);
        ED_ASSERT(node->references == 0);
        nodes->free_first = node->next;
    }
    ed_memory_allow(node, sizeof(*node));
    ed_memory_undefined(node, sizeof(*node));
    node->references = 1;
    node->next = ED_TREE_NONE;
    node->count = 0;
    node->level = (uint16_t)level;
    nodes->count_free -= 1;
    return index;
}

static void node_make_free(ed_tree_nodes *nodes, uint32_t index) {
    ed_tree_node *node = ed_tree_node_at(nodes, index);
    ED_ASSERT(node->references == 0);
    ED_ASSERT(nodes->count_free < nodes->count_total);
    node->next = nodes->free_first;
    nodes->free_first = index;
    nodes->count_free += 1;
    ed_memory_forbid(node->slots, NODE_ITEMS_BYTES);
}

void ed_tree_retain(ed_tree_nodes *nodes, uint32_t index) {
    if (index == ED_TREE_NONE) return;
    ed_tree_node *node = ed_tree_node_at(nodes, index);
    ED_ASSERT(node->references > 0);
    ED_ASSERT(node->references < UINT32_MAX);
    node->references += 1;
}

void ed_tree_release(ed_tree_nodes *nodes, uint32_t index) {
    if (index == ED_TREE_NONE) return;
    ed_tree_node *node = ed_tree_node_at(nodes, index);
    ED_ASSERT(node->references > 0);
    node->references -= 1;
    if (node->references > 0) return;
    node->next = nodes->pending_first;
    nodes->pending_first = index;
}

void ed_tree_nodes_reclaim(ed_tree_nodes *nodes, uint32_t steps) {
    ED_ASSERT(steps > 0);
    ED_ASSERT(nodes->count_free <= nodes->count_total);
    for (uint32_t step = 0; step < steps && nodes->pending_first != ED_TREE_NONE; step += 1) {
        const uint32_t index = nodes->pending_first;
        const ed_tree_node *node = ed_tree_node_at(nodes, index);
        ED_ASSERT(node->references == 0);
        nodes->pending_first = node->next;
        const uint32_t children = node->level > 0 ? node->count : 0;
        for (uint32_t at = 0; at < children; at += 1) ed_tree_release(nodes, node->slots[at]);
        node_make_free(nodes, index);
    }
}

static void node_retain_children(ed_tree_nodes *nodes, const ed_tree_node *node) {
    ED_ASSERT(node->references > 0);
    ED_ASSERT(node->count <= ED_TREE_NODE_ITEMS_MAX);
    if (node->level == 0) return;
    for (uint32_t at = 0; at < node->count; at += 1) ed_tree_retain(nodes, node->slots[at]);
}

uint32_t ed_tree_node_own(ed_tree_nodes *nodes, uint32_t index) {
    ed_tree_node *node = ed_tree_node_at(nodes, index);
    ED_ASSERT(node->references > 0);
    if (node->references == 1) return index;
    const uint32_t copy_index = ed_tree_node_take(nodes, node->level);
    ED_ASSERT(copy_index != index);
    ed_tree_node *copy = ed_tree_node_at(nodes, copy_index);
    ED_ASSERT(copy->level == node->level);
    copy->count = node->count;
    for (uint32_t at = 0; at < node->count; at += 1) {
        const ed_tree_item item = ed_tree_node_item(node, at);
        ed_tree_node_item_set(copy, at, &item);
    }
    node->references -= 1;
    node_retain_children(nodes, node);
    return copy_index;
}

void ed_tree_node_empty(ed_tree_nodes *nodes, uint32_t index) {
    ed_tree_node *node = ed_tree_node_at(nodes, index);
    ED_ASSERT(node->references > 0);
    ED_ASSERT(node->count <= ED_TREE_NODE_ITEMS_MAX);
    node->references -= 1;
    if (node->references == 0) {
        node_make_free(nodes, index);
    } else {
        node_retain_children(nodes, node);
    }
}

ed_tree_item ed_tree_node_item(const ed_tree_node *node, uint32_t at) {
    ED_ASSERT(at < node->count);
    ED_ASSERT(node->count <= ED_TREE_NODE_ITEMS_MAX);
    ed_tree_item item = {.slot = node->slots[at]};
    for (uint32_t sum = 0; sum < ED_TREE_SUMS; sum += 1) item.sums.of[sum] = node->sums[sum][at];
    return item;
}

void ed_tree_node_item_set(ed_tree_node *node, uint32_t at, const ed_tree_item *item) {
    ED_ASSERT(at < ED_TREE_NODE_ITEMS_MAX);
    ED_ASSERT(item->sums.of[0] > 0);
    node->slots[at] = item->slot;
    for (uint32_t sum = 0; sum < ED_TREE_SUMS; sum += 1) node->sums[sum][at] = item->sums.of[sum];
}

static inline node_lanes node_load(const uint32_t *from) {
    node_lanes loaded;
    __builtin_memcpy(&loaded, from, sizeof(loaded));
    return loaded;
}

// A key adds up the items of about 20 nodes, and it is a third of its time. So the four sums go
// together, and each vector is one of them until the end.
ed_tree_sums ed_tree_node_before(const ed_tree_node *node, uint32_t at) {
    _Static_assert(ED_TREE_SUMS == NODE_LANES, "each sum ends in its lane");
    ED_ASSERT(at <= node->count);
    ED_ASSERT(node->count <= ED_TREE_NODE_ITEMS_MAX);
    const uint32_t *masks = &node_masks[ED_TREE_NODE_ITEMS_MAX - at];
    node_lanes first = {0};
    node_lanes second = {0};
    node_lanes third = {0};
    node_lanes fourth = {0};
    // Nobody wrote the items after the last one. The mask leaves them out.
    for (uint32_t lane = 0; lane < ED_TREE_NODE_ITEMS_MAX; lane += NODE_LANES) {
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
    ed_tree_sums before;
    __builtin_memcpy(&before, &added, sizeof(before));
    return before;
}

ed_tree_sums ed_tree_node_total(const ed_tree_node *node) {
    ED_ASSERT(node->count > 0);
    const ed_tree_sums total = ed_tree_node_before(node, node->count);
    ED_ASSERT(total.of[0] > 0);
    return total;
}

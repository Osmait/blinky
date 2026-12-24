#include "base/tree_check.h"

#include "base/assert.h"
#include "base/tree.h"
#include "base/tree_nodes.h"

#include <stdbool.h>
#include <stdint.h>

typedef struct walk {
    uint32_t count;
    uint32_t nodes[BK_TREE_HEIGHT_MAX];
    uint32_t at[BK_TREE_HEIGHT_MAX];
} walk;

static void walk_add(walk *path, uint32_t index, uint32_t at) {
    BK_ASSERT(path->count < BK_TREE_HEIGHT_MAX);
    path->nodes[path->count] = index;
    path->at[path->count] = at;
    path->count += 1;
}

static void node_check(const bk_tree_node *node, bool is_root) {
    BK_ASSERT(node->references > 0);
    BK_ASSERT(node->level < BK_TREE_HEIGHT_MAX);
    BK_ASSERT(node->count <= BK_TREE_NODE_ITEMS_MAX);
    const uint32_t count_min = node->level > 0 ? 2U : 1U;
    BK_ASSERT(node->count >= (is_root ? count_min : (BK_TREE_NODE_ITEMS_MAX / 3U)));
    for (uint32_t at = 0; at < node->count; at += 1) {
        const bk_tree_item item = bk_tree_node_item(node, at);
        BK_ASSERT(item.sums.of[0] > 0);
        if (node->level > 0 || at == 0) continue;
        const bk_tree_item before = bk_tree_node_item(node, at - 1U);
        BK_ASSERT(before.slot + before.sums.of[0] != item.slot);
    }
}

void tree_check(const bk_tree_nodes *nodes, uint32_t root) {
    if (root == BK_TREE_NONE) return;
    node_check(bk_tree_node_at(nodes, root), true);
    walk path = {.count = 0};
    walk_add(&path, root, 0);
    // Each turn goes down to one child or up once, so it ends after twice the nodes of the tree.
    while (path.count > 0) {
        const bk_tree_node *node = bk_tree_node_at(nodes, path.nodes[path.count - 1U]);
        uint32_t *at = &path.at[path.count - 1U];
        if (node->level == 0 || *at == node->count) {
            path.count -= 1;
            continue;
        }
        const bk_tree_item item = bk_tree_node_item(node, *at);
        *at += 1;
        const bk_tree_node *child = bk_tree_node_at(nodes, item.slot);
        BK_ASSERT(child->level + 1U == node->level);
        node_check(child, false);
        const bk_tree_sums total = bk_tree_node_total(child);
        for (uint32_t sum = 0; sum < BK_TREE_SUMS; sum += 1) {
            BK_ASSERT(total.of[sum] == item.sums.of[sum]);
        }
        walk_add(&path, item.slot, 0);
    }
}

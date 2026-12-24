// The nodes of the trees of one document. Trees share them, and each one counts who points to it.
//
// Only the thread of the writer calls these functions. Other threads only read nodes that a version
// of theirs keeps alive, through a copy of `bk_tree_nodes` made when that version was taken.
#pragma once

#include "base/arena.h"

#include <stdint.h>

#define BK_TREE_NONE UINT32_MAX
#define BK_TREE_SUMS 4U
#define BK_TREE_NODE_ITEMS_MAX 24U
#define BK_TREE_CHUNK_NODES 16U

/// What is added up. The first one is the size of an item: it is never zero, and places in the tree
/// are measured with it.
typedef struct bk_tree_sums {
    uint32_t of[BK_TREE_SUMS];
} bk_tree_sums;

/// In a leaf, `slot` belongs to whoever uses the tree. Above, it is the index of a node.
typedef struct bk_tree_item {
    uint32_t slot;
    bk_tree_sums sums;
} bk_tree_item;

/// The first two fields are only for the thread that writes. Another thread that reads an old
/// version may not look at them, not even in an assertion: they change while it reads.
typedef struct bk_tree_node {
    uint32_t references;
    uint32_t next; // In a list of nodes that nobody points to.
    uint16_t count;
    uint16_t level; // Zero in a leaf.
    uint32_t reserved;
    uint32_t slots[BK_TREE_NODE_ITEMS_MAX];
    uint32_t sums[BK_TREE_SUMS][BK_TREE_NODE_ITEMS_MAX];
} bk_tree_node;

typedef struct bk_tree_nodes {
    bk_tree_node **chunks;
    uint32_t count_total;
    uint32_t count_free;
    uint32_t count_fresh; // From this index on, nobody has touched them, nor the pages they are in.
    uint32_t free_first;
    uint32_t pending_first; // Nobody points to them, but their children do not know it yet.
    uint32_t leaf_items; // Of all the leaves that are not free, so of any tree there are no more.
} bk_tree_nodes;

/// No nodes at all. `bk_tree_nodes_add` gives them.
bk_tree_nodes bk_tree_nodes_empty(void);

/// Adds `count` nodes, a multiple of `BK_TREE_CHUNK_NODES`. The pieces of earlier arenas stay in
/// use, so they must live as long as the nodes. While the arena measures, nothing is added.
void bk_tree_nodes_add(bk_tree_nodes *nodes, bk_arena *arena, uint32_t count);

/// The pointer is valid while somebody points to the node.
bk_tree_node *bk_tree_node_at(const bk_tree_nodes *nodes, uint32_t index);

/// An empty node with one reference. Whoever starts a change makes sure that there are enough.
uint32_t bk_tree_node_take(bk_tree_nodes *nodes, uint32_t level);

/// One more reference. `BK_TREE_NONE` is an empty tree, and has none.
void bk_tree_retain(bk_tree_nodes *nodes, uint32_t index);

/// One reference less. If it was the last one, the node waits for `bk_tree_nodes_reclaim`.
void bk_tree_release(bk_tree_nodes *nodes, uint32_t index);

/// Makes free up to `steps` of the nodes that wait, with one step for each one.
void bk_tree_nodes_reclaim(bk_tree_nodes *nodes, uint32_t steps);

/// How many items a node has from now on. Whoever says it writes them too.
void bk_tree_node_count_set(bk_tree_nodes *nodes, bk_tree_node *node, uint32_t count);

/// The same node if nobody else points to it, or a copy. It takes a reference and gives another.
uint32_t bk_tree_node_own(bk_tree_nodes *nodes, uint32_t index);

/// Gives back a node after its items were taken out of it. Their references go with them: if the
/// node has other owners, it keeps its own.
void bk_tree_node_empty(bk_tree_nodes *nodes, uint32_t index);

bk_tree_item bk_tree_node_item(const bk_tree_node *node, uint32_t at);
void bk_tree_node_item_set(bk_tree_node *node, uint32_t at, const bk_tree_item *item);

/// What the items on the left of one have.
bk_tree_sums bk_tree_node_before(const bk_tree_node *node, uint32_t at);
bk_tree_sums bk_tree_node_total(const bk_tree_node *node);

/// Only the first sum of the total, with much less work.
uint32_t bk_tree_node_size(const bk_tree_node *node);
/// The same for another sum, which may be zero.
uint32_t bk_tree_node_sum(const bk_tree_node *node, uint32_t sum);

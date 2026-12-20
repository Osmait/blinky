// The nodes of the trees of one document. Trees share them, and each one counts who points to it.
//
// Only the thread of the writer calls these functions. Other threads only read nodes that a version
// of theirs keeps alive, through a copy of `blk_tree_nodes` made when that version was taken.
#pragma once

#include "base/arena.h"

#include <stdint.h>

#define BLK_TREE_NONE UINT32_MAX
#define BLK_TREE_SUMS 4U
#define BLK_TREE_NODE_ITEMS_MAX 24U
#define BLK_TREE_CHUNK_NODES 16U

/// What is added up. The first one is the size of an item: it is never zero, and places in the tree
/// are measured with it.
typedef struct blk_tree_sums {
    uint32_t of[BLK_TREE_SUMS];
} blk_tree_sums;

/// In a leaf, `slot` belongs to whoever uses the tree. Above, it is the index of a node.
typedef struct blk_tree_item {
    uint32_t slot;
    blk_tree_sums sums;
} blk_tree_item;

/// The first two fields are only for the thread that writes. Another thread that reads an old
/// version may not look at them, not even in an assertion: they change while it reads.
typedef struct blk_tree_node {
    uint32_t references;
    uint32_t next; // In a list of nodes that nobody points to.
    uint16_t count;
    uint16_t level; // Zero in a leaf.
    uint32_t reserved;
    uint32_t slots[BLK_TREE_NODE_ITEMS_MAX];
    uint32_t sums[BLK_TREE_SUMS][BLK_TREE_NODE_ITEMS_MAX];
} blk_tree_node;

typedef struct blk_tree_nodes {
    blk_tree_node **chunks;
    uint32_t count_total;
    uint32_t count_free;
    uint32_t count_fresh; // From this index on, nobody has touched them, nor the pages they are in.
    uint32_t free_first;
    uint32_t pending_first; // Nobody points to them, but their children do not know it yet.
} blk_tree_nodes;

/// No nodes at all. `blk_tree_nodes_add` gives them.
blk_tree_nodes blk_tree_nodes_empty(void);

/// Adds `count` nodes, a multiple of `BLK_TREE_CHUNK_NODES`. The pieces of earlier arenas stay in
/// use, so they must live as long as the nodes. While the arena measures, nothing is added.
void blk_tree_nodes_add(blk_tree_nodes *nodes, blk_arena *arena, uint32_t count);

/// The pointer is valid while somebody points to the node.
blk_tree_node *blk_tree_node_at(const blk_tree_nodes *nodes, uint32_t index);

/// An empty node with one reference. Whoever starts a change makes sure that there are enough.
uint32_t blk_tree_node_take(blk_tree_nodes *nodes, uint32_t level);

/// One more reference. `BLK_TREE_NONE` is an empty tree, and has none.
void blk_tree_retain(blk_tree_nodes *nodes, uint32_t index);

/// One reference less. If it was the last one, the node waits for `blk_tree_nodes_reclaim`.
void blk_tree_release(blk_tree_nodes *nodes, uint32_t index);

/// Makes free up to `steps` of the nodes that wait, with one step for each one.
void blk_tree_nodes_reclaim(blk_tree_nodes *nodes, uint32_t steps);

/// The same node if nobody else points to it, or a copy. It takes a reference and gives another.
uint32_t blk_tree_node_own(blk_tree_nodes *nodes, uint32_t index);

/// Gives back a node after its items were taken out of it. Their references go with them: if the
/// node has other owners, it keeps its own.
void blk_tree_node_empty(blk_tree_nodes *nodes, uint32_t index);

blk_tree_item blk_tree_node_item(const blk_tree_node *node, uint32_t at);
void blk_tree_node_item_set(blk_tree_node *node, uint32_t at, const blk_tree_item *item);

/// What the items on the left of one have.
blk_tree_sums blk_tree_node_before(const blk_tree_node *node, uint32_t at);
blk_tree_sums blk_tree_node_total(const blk_tree_node *node);

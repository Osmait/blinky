// The nodes of the trees of one document. Trees share them, and each one counts who points to it.
//
// Only the thread of the writer calls these functions. Other threads only read nodes that a version
// of theirs keeps alive, through a copy of `ed_tree_nodes` made when that version was taken.
#pragma once

#include "base/arena.h"

#include <stdint.h>

#define ED_TREE_NONE UINT32_MAX
#define ED_TREE_SUMS 4U
#define ED_TREE_NODE_ITEMS_MAX 24U
#define ED_TREE_CHUNK_NODES 16U

/// What is added up. The first one is the size of an item: it is never zero, and places in the tree
/// are measured with it.
typedef struct ed_tree_sums {
    uint32_t of[ED_TREE_SUMS];
} ed_tree_sums;

/// In a leaf, `slot` belongs to whoever uses the tree. Above, it is the index of a node.
typedef struct ed_tree_item {
    uint32_t slot;
    ed_tree_sums sums;
} ed_tree_item;

/// The first two fields are only for the thread that writes. Another thread that reads an old
/// version may not look at them, not even in an assertion: they change while it reads.
typedef struct ed_tree_node {
    uint32_t references;
    uint32_t next; // In a list of nodes that nobody points to.
    uint16_t count;
    uint16_t level; // Zero in a leaf.
    uint32_t reserved;
    uint32_t slots[ED_TREE_NODE_ITEMS_MAX];
    uint32_t sums[ED_TREE_SUMS][ED_TREE_NODE_ITEMS_MAX];
} ed_tree_node;

typedef struct ed_tree_nodes {
    ed_tree_node **chunks;
    uint32_t count_total;
    uint32_t count_free;
    uint32_t count_fresh; // From this index on, nobody has touched them, nor the pages they are in.
    uint32_t free_first;
    uint32_t pending_first; // Nobody points to them, but their children do not know it yet.
} ed_tree_nodes;

/// No nodes at all. `ed_tree_nodes_add` gives them.
ed_tree_nodes ed_tree_nodes_empty(void);

/// Adds `count` nodes, a multiple of `ED_TREE_CHUNK_NODES`. The pieces of earlier arenas stay in
/// use, so they must live as long as the nodes. While the arena measures, nothing is added.
void ed_tree_nodes_add(ed_tree_nodes *nodes, ed_arena *arena, uint32_t count);

/// The pointer is valid while somebody points to the node.
ed_tree_node *ed_tree_node_at(const ed_tree_nodes *nodes, uint32_t index);

/// An empty node with one reference. Whoever starts a change makes sure that there are enough.
uint32_t ed_tree_node_take(ed_tree_nodes *nodes, uint32_t level);

/// One more reference. `ED_TREE_NONE` is an empty tree, and has none.
void ed_tree_retain(ed_tree_nodes *nodes, uint32_t index);

/// One reference less. If it was the last one, the node waits for `ed_tree_nodes_reclaim`.
void ed_tree_release(ed_tree_nodes *nodes, uint32_t index);

/// Makes free up to `steps` of the nodes that wait, with one step for each one.
void ed_tree_nodes_reclaim(ed_tree_nodes *nodes, uint32_t steps);

/// The same node if nobody else points to it, or a copy. It takes a reference and gives another.
uint32_t ed_tree_node_own(ed_tree_nodes *nodes, uint32_t index);

/// Gives back a node after its items were taken out of it. Their references go with them: if the
/// node has other owners, it keeps its own.
void ed_tree_node_empty(ed_tree_nodes *nodes, uint32_t index);

ed_tree_item ed_tree_node_item(const ed_tree_node *node, uint32_t at);
void ed_tree_node_item_set(ed_tree_node *node, uint32_t at, const ed_tree_item *item);

/// What the items on the left of one have.
ed_tree_sums ed_tree_node_before(const ed_tree_node *node, uint32_t at);
ed_tree_sums ed_tree_node_total(const ed_tree_node *node);

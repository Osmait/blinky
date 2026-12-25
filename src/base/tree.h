// A B+ tree that keeps its old versions, and knows the sums of everything before any place.
//
// A tree is the index of its root, or `BK_TREE_NONE` if it is empty. Whoever has it owns one
// reference to it. `docs/budgets/tree.md` says what it costs.
#pragma once

#include "base/tree_nodes.h"

#include <stdbool.h>
#include <stdint.h>

#define BK_TREE_HEIGHT_MAX 12U
#define BK_TREE_RUN_ITEMS_MAX (2U * (BK_TREE_NODE_ITEMS_MAX + 1U))

/// Items one after the other.
typedef struct bk_tree_run {
    uint32_t count;
    bk_tree_item items[BK_TREE_RUN_ITEMS_MAX];
} bk_tree_run;

typedef struct bk_tree_goal {
    uint32_t sum; // Which one is `target` measured with.
    uint32_t target;
    // Between two items: the one that ends there, or else the one that starts.
    bool ends_inside;
} bk_tree_goal;

typedef struct bk_tree_found {
    bk_tree_item item;
    bk_tree_sums before; // Of everything before the item.
} bk_tree_found;

/// What is between two places changes for a few items, or for another tree.
typedef struct bk_tree_change {
    bk_tree_sums start;       // Everything before the change.
    bk_tree_sums end;         // The same, and what is removed.
    const bk_tree_item *item; // What enters, or NULL.
    uint32_t tree;            // What enters, or `BK_TREE_NONE`. Its reference is taken.
} bk_tree_change;

bk_tree_sums bk_tree_sums_add(const bk_tree_sums *left, const bk_tree_sums *right);

/// Each number of `part` is at most the one of `whole`.
bk_tree_sums bk_tree_sums_subtract(const bk_tree_sums *whole, const bk_tree_sums *part);

bk_tree_sums bk_tree_total(const bk_tree_nodes *nodes, uint32_t root);

/// Only the first sum of the total, with much less work.
uint32_t bk_tree_size(const bk_tree_nodes *nodes, uint32_t root);

/// The tree is not empty. A target after the end finds the last item.
bk_tree_found bk_tree_find(const bk_tree_nodes *nodes, uint32_t root, const bk_tree_goal *goal);

/// Where an item is, only with the first sum. Enough to read it, and much less work.
typedef struct bk_tree_spot {
    uint32_t slot;
    uint32_t start;
    uint32_t size;
    uint32_t at; // In its leaf.
    const bk_tree_node *leaf;
} bk_tree_spot;

/// The same item as `bk_tree_find` with the first sum.
bk_tree_spot bk_tree_find_spot(
    const bk_tree_nodes *nodes, uint32_t root, uint32_t target, bool ends_inside);

/// The leaf where a byte is, or where the last one is. `before` gets what there is before the leaf.
const bk_tree_node *bk_tree_leaf(
    const bk_tree_nodes *nodes, uint32_t root, uint32_t target, bk_tree_sums *before);

typedef struct bk_tree_counts {
    uint32_t items;
    uint32_t leaves;
    uint32_t nodes; // With the leaves.
    uint32_t own;   // The nodes that are only of this tree. A change writes in them, or frees them.
} bk_tree_counts;

/// Goes over all the nodes.
bk_tree_counts bk_tree_count(const bk_tree_nodes *nodes, uint32_t root);

/// The same as below, for trees of up to this height. An empty one has zero.
uint32_t bk_tree_nodes_needed_at(uint32_t height);

/// How many free nodes a change may need, if `added` enters. Check it before, because a change
/// cannot fail.
uint32_t bk_tree_nodes_needed(const bk_tree_nodes *nodes, uint32_t root, uint32_t added);

/// Changes the tree. What was removed goes to `removed` if it was in one leaf, and then the answer
/// is `BK_TREE_NONE`. Or else it is a tree, and `removed` is empty.
uint32_t bk_tree_replace(
    bk_tree_nodes *nodes, uint32_t *root, const bk_tree_change *change, bk_tree_run *removed);

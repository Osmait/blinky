// A B+ tree that keeps its old versions, and knows the sums of everything before any place.
//
// A tree is the index of its root, or `BLK_TREE_NONE` if it is empty. Whoever has it owns one
// reference to it. `docs/budgets/tree.md` says what it costs.
#pragma once

#include "base/tree_nodes.h"

#include <stdbool.h>
#include <stdint.h>

#define BLK_TREE_HEIGHT_MAX 12U
#define BLK_TREE_RUN_ITEMS_MAX (2U * (BLK_TREE_NODE_ITEMS_MAX + 1U))

/// Items one after the other.
typedef struct blk_tree_run {
    uint32_t count;
    blk_tree_item items[BLK_TREE_RUN_ITEMS_MAX];
} blk_tree_run;

typedef struct blk_tree_goal {
    uint32_t sum; // Which one is `target` measured with.
    uint32_t target;
    // Between two items: the one that ends there, or else the one that starts.
    bool ends_inside;
} blk_tree_goal;

typedef struct blk_tree_found {
    blk_tree_item item;
    blk_tree_sums before; // Of everything before the item.
} blk_tree_found;

/// What is between two places changes for a few items, or for another tree.
typedef struct blk_tree_change {
    blk_tree_sums start;       // Everything before the change.
    blk_tree_sums end;         // The same, and what is removed.
    const blk_tree_item *item; // What enters, or NULL.
    uint32_t tree;             // What enters, or `BLK_TREE_NONE`. Its reference is taken.
} blk_tree_change;

blk_tree_sums blk_tree_sums_add(const blk_tree_sums *left, const blk_tree_sums *right);

/// Each number of `part` is at most the one of `whole`.
blk_tree_sums blk_tree_sums_subtract(const blk_tree_sums *whole, const blk_tree_sums *part);

blk_tree_sums blk_tree_total(const blk_tree_nodes *nodes, uint32_t root);

/// The tree is not empty. A target after the end finds the last item.
blk_tree_found blk_tree_find(const blk_tree_nodes *nodes, uint32_t root, const blk_tree_goal *goal);

/// Where an item is, only with the first sum. Enough to read it, and much less work.
typedef struct blk_tree_spot {
    uint32_t slot;
    uint32_t start;
    uint32_t size;
} blk_tree_spot;

/// The same item as `blk_tree_find` with the first sum.
blk_tree_spot blk_tree_find_spot(
    const blk_tree_nodes *nodes, uint32_t root, uint32_t target, bool ends_inside);

/// The leaf where a byte is, or where the last one is. `before` gets what there is before the leaf.
const blk_tree_node *blk_tree_leaf(
    const blk_tree_nodes *nodes, uint32_t root, uint32_t target, blk_tree_sums *before);

typedef struct blk_tree_counts {
    uint32_t items;
    uint32_t leaves;
} blk_tree_counts;

/// Goes over all the leaves.
blk_tree_counts blk_tree_count(const blk_tree_nodes *nodes, uint32_t root);

/// How many free nodes a change may need, if `added` enters. Check it before, because a change
/// cannot fail.
uint32_t blk_tree_nodes_needed(const blk_tree_nodes *nodes, uint32_t root, uint32_t added);

/// Changes the tree. What was removed goes to `removed` if it was in one leaf, and then the answer
/// is `BLK_TREE_NONE`. Or else it is a tree, and `removed` is empty.
uint32_t blk_tree_replace(
    blk_tree_nodes *nodes, uint32_t *root, const blk_tree_change *change, blk_tree_run *removed);

/// Goes over the whole tree, and stops the program if anything in it is wrong.
void blk_tree_check(const blk_tree_nodes *nodes, uint32_t root);

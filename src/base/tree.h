// A B+ tree that keeps its old versions, and knows the sums of everything before any place.
//
// A tree is the index of its root, or `ED_TREE_NONE` if it is empty. Whoever has it owns one
// reference to it. `docs/budgets/tree.md` says what it costs.
#pragma once

#include "base/tree_nodes.h"

#include <stdbool.h>
#include <stdint.h>

#define ED_TREE_HEIGHT_MAX 12U
#define ED_TREE_RUN_ITEMS_MAX (2U * (ED_TREE_NODE_ITEMS_MAX + 1U))

/// Items one after the other.
typedef struct ed_tree_run {
    uint32_t count;
    ed_tree_item items[ED_TREE_RUN_ITEMS_MAX];
} ed_tree_run;

typedef struct ed_tree_goal {
    uint32_t sum; // Which one is `target` measured with.
    uint32_t target;
    // Between two items: the one that ends there, or else the one that starts.
    bool ends_inside;
} ed_tree_goal;

typedef struct ed_tree_found {
    ed_tree_item item;
    ed_tree_sums before; // Of everything before the item.
} ed_tree_found;

/// What is between two places changes for a few items, or for another tree.
typedef struct ed_tree_change {
    ed_tree_sums start;       // Everything before the change.
    ed_tree_sums end;         // The same, and what is removed.
    const ed_tree_item *item; // What enters, or NULL.
    uint32_t tree;            // What enters, or `ED_TREE_NONE`. Its reference is taken.
} ed_tree_change;

ed_tree_sums ed_tree_sums_add(const ed_tree_sums *left, const ed_tree_sums *right);

/// Each number of `part` is at most the one of `whole`.
ed_tree_sums ed_tree_sums_subtract(const ed_tree_sums *whole, const ed_tree_sums *part);

ed_tree_sums ed_tree_total(const ed_tree_nodes *nodes, uint32_t root);

/// The tree is not empty. A target after the end finds the last item.
ed_tree_found ed_tree_find(const ed_tree_nodes *nodes, uint32_t root, const ed_tree_goal *goal);

/// Where an item is, only with the first sum. Enough to read it, and much less work.
typedef struct ed_tree_spot {
    uint32_t slot;
    uint32_t start;
    uint32_t size;
} ed_tree_spot;

/// The same item as `ed_tree_find` with the first sum.
ed_tree_spot ed_tree_find_spot(
    const ed_tree_nodes *nodes, uint32_t root, uint32_t target, bool ends_inside);

/// The leaf where a byte is, or where the last one is. `before` gets what there is before the leaf.
const ed_tree_node *ed_tree_leaf(
    const ed_tree_nodes *nodes, uint32_t root, uint32_t target, ed_tree_sums *before);

typedef struct ed_tree_counts {
    uint32_t items;
    uint32_t leaves;
} ed_tree_counts;

/// Goes over all the leaves.
ed_tree_counts ed_tree_count(const ed_tree_nodes *nodes, uint32_t root);

/// How many free nodes a change may need, if `added` enters. Check it before, because a change
/// cannot fail.
uint32_t ed_tree_nodes_needed(const ed_tree_nodes *nodes, uint32_t root, uint32_t added);

/// Changes the tree. What was removed goes to `removed` if it was in one leaf, and then the answer
/// is `ED_TREE_NONE`. Or else it is a tree, and `removed` is empty.
uint32_t ed_tree_replace(
    ed_tree_nodes *nodes, uint32_t *root, const ed_tree_change *change, ed_tree_run *removed);

/// Goes over the whole tree, and stops the program if anything in it is wrong.
void ed_tree_check(const ed_tree_nodes *nodes, uint32_t root);

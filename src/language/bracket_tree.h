// The brackets of a text in a B+ tree of their own, so that an edit moves all that comes after it
// by changing one of them. Each node knows its rest: what is left of its brackets once the pairs
// that close inside of it are taken out (`bracket_rest.h`). `docs/budgets/brackets.md` says how,
// and ADR 0011 says why it is not the tree of the text.
//
// A bracket has a key, the byte where it starts plus one. This file knows nothing of the text: its
// owner says which brackets there are, and from which byte to which one.
#pragma once

#include "base/arena.h"
#include "edit/brackets.h"
#include "rules/grammar.h"

#include <stdbool.h>
#include <stdint.h>

#define BK_BRACKET_NODE_BYTES 512U
#define BK_BRACKET_LEAF_MAX 100U
#define BK_BRACKET_BRANCH_MAX 24U
#define BK_BRACKET_RUNS_MAX 77U
#define BK_BRACKET_LEVELS_MAX 9U
#define BK_BRACKET_GAP_MAX 4095U
#define BK_BRACKET_ITEMS_MAX (1U << 28U)
#define BK_BRACKET_UNMET_MAX 16U
#define BK_BRACKET_REST_NONE UINT8_MAX // It is too long, or too deep, and nobody plays it.

/// The least indentation of some lines, when all of them are blank, and when nobody knows it.
#define BK_BRACKET_LEAD_NONE UINT32_MAX
#define BK_BRACKET_LEAD_UNKNOWN (UINT32_MAX - 1U)

typedef struct bk_bracket_run {
    uint16_t kind;
    uint16_t count;
} bk_bracket_run;

/// Each item has its kind in the high bits, or zero if there is no bracket, and how far its key is
/// from the one before.
typedef struct bk_bracket_leaf {
    uint32_t items[BK_BRACKET_LEAF_MAX];
    uint8_t rest[BK_BRACKET_LEAF_MAX]; // Which items are left.
} bk_bracket_leaf;

typedef struct bk_bracket_branch {
    uint32_t children[BK_BRACKET_BRANCH_MAX];
    uint32_t sizes[BK_BRACKET_BRANCH_MAX]; // From the last key before a child to its last one.
    bk_bracket_run rest[BK_BRACKET_RUNS_MAX];
} bk_bracket_branch;

typedef struct bk_bracket_node {
    uint8_t count;
    uint8_t rest_count; // Or BK_BRACKET_REST_NONE.
    // How many brackets it opens at once at most, whatever is open before it. It stops at 255.
    uint8_t height;
    bool is_rest_known;
    // The least indentation of the lines that start after the last key before it, up to its last
    // one, or BK_BRACKET_LEAD_NONE or BK_BRACKET_LEAD_UNKNOWN.
    uint32_t lead;
    uint32_t state; // Of a branch: its place in `states` plus one, or zero.
    union {
        bk_bracket_leaf leaf;
        bk_bracket_branch branch;
    } of;
} bk_bracket_node;

/// What a branch did to the open brackets that it was read with (`bracket_state.h`): it closed the
/// last `looked` ones, and it left others open.
typedef struct bk_bracket_state {
    uint32_t depth;  // How many were open.
    uint32_t height; // At most how many more were open at once.
    uint32_t looked;
    uint32_t left;
    uint32_t unmet_count;
    uint32_t left_keys[BK_BRACKETS_DEPTH_MAX]; // From the last key before the branch.
    uint16_t left_kinds[BK_BRACKETS_DEPTH_MAX];
    uint16_t looked_kinds[BK_BRACKETS_DEPTH_MAX];
    uint16_t unmet[BK_BRACKET_UNMET_MAX]; // The kinds that had nothing to close.
    bool is_known;
    bool is_full; // Some bracket was text, because it was too deep.
    bool is_lost; // Too many kinds had nothing to close. It is not read again until it changes.
} bk_bracket_state;

/// Which brackets are open before a key, kept for the next question. It is so until a bracket
/// before that key changes.
typedef struct bk_bracket_near {
    uint32_t key;    // Zero for none.
    uint32_t before; // The key of the last item before it, or zero.
    uint32_t depth;
    uint32_t keys[BK_BRACKETS_DEPTH_MAX];
    uint16_t kinds[BK_BRACKETS_DEPTH_MAX];
} bk_bracket_near;

/// A run of a rest while it is made, and where it comes from.
typedef struct bk_bracket_draft {
    uint16_t kind;
    uint16_t count;
    uint8_t child; // Or the item, in a leaf.
    uint8_t entry; // Of the rest of that child.
} bk_bracket_draft;

typedef struct bk_bracket_tree {
    const bk_languages *languages;
    bk_bracket_node *nodes;
    bk_bracket_draft *draft;
    bk_bracket_state *states; // One for each branch that a question reads without its rest.
    uint32_t states_max;
    uint32_t states_top;  // From this one on, nobody has used them.
    uint32_t states_free; // The first one that is free, plus one, and `depth` says the next.
    uint32_t nodes_max;
    uint32_t nodes_top; // From this one on, nobody has used them.
    uint32_t nodes_free;
    uint32_t free_first;
    uint32_t root;
    uint32_t levels; // With the one of the leaves.
    uint32_t size;   // The last key, or zero without items.
    bk_bracket_near near;
    bool is_cut; // The last leaves went, because there was no room. Its owner reads it.
} bk_bracket_tree;

/// A node, and its level: 0 for the root.
typedef struct bk_bracket_child {
    uint32_t node;
    uint32_t level;
} bk_bracket_child;

/// The way to an item, or to the end of the last leaf.
typedef struct bk_bracket_path {
    uint32_t nodes[BK_BRACKET_LEVELS_MAX];
    uint32_t at[BK_BRACKET_LEVELS_MAX];
    uint32_t before; // The key of the item before it, or zero.
} bk_bracket_path;

/// Some brackets instead of others, in order.
typedef struct bk_bracket_edit {
    bk_bracket_tree *tree;
    bk_bracket_path path; // The first old item that is still to look at.
    uint32_t key;         // The last one that was put, or the one before the edit.
    uint32_t key_old;     // Of the last old item that it went over, as it was before the edit.
    uint32_t end_old;     // The old items before this key go.
} bk_bracket_edit;

typedef struct bk_bracket_put {
    uint32_t key;
    uint32_t kind;
    uint32_t
        lead; // Of the lines after the bracket before it, up to its own, if it goes at the end.
} bk_bracket_put;

/// Where its nodes are, and what is known of its branches.
typedef struct bk_bracket_room {
    bk_bracket_node *nodes;
    bk_bracket_state *states;
    uint32_t nodes_max;
    uint32_t states_max;
} bk_bracket_room;

/// Over an arena that measures it only counts. `items_max` items always have room.
bk_bracket_room bk_bracket_room_create(bk_arena *arena, uint32_t items_max);

/// Goes to a larger room, with all that it has. The one before is not used any more.
void bk_bracket_tree_grow(bk_bracket_tree *tree, const bk_bracket_room *room);

/// The same as for a room.
bk_bracket_tree bk_bracket_tree_create(
    bk_arena *arena, const bk_languages *languages, uint32_t items_max);

void bk_bracket_tree_clear(bk_bracket_tree *tree);

/// Instead of the items with a key from `key_first` on and before `end_old`, the ones that are put
/// next. Nothing else touches the tree until `bk_bracket_tree_end`.
bk_bracket_edit bk_bracket_tree_begin(bk_bracket_tree *tree, uint32_t key_first, uint32_t end_old);

/// The keys go up. Without room, the last leaves of the tree go. False if there is still none: then
/// the edit is over, and nothing is left after the last key that was put. Its owner cuts the tree
/// from some key that was already right.
bool bk_bracket_tree_put(bk_bracket_edit *edit, const bk_bracket_put *put);

/// What was at `end_old` is now at `end_new`, and the rest moves with it. False as before.
bool bk_bracket_tree_end(bk_bracket_edit *edit, uint32_t end_new);

/// Takes out all the items from a key on.
void bk_bracket_tree_cut(bk_bracket_tree *tree, uint32_t key);

/// The first item with that key or a later one.
bk_bracket_path bk_bracket_tree_seek(const bk_bracket_tree *tree, uint32_t key);

/// The next item, or the end. The path is not at the end.
void bk_bracket_path_next(const bk_bracket_tree *tree, bk_bracket_path *path);

/// The leaf of a path, and whether it is after the last item.
const bk_bracket_node *bk_bracket_path_leaf(
    const bk_bracket_tree *tree, const bk_bracket_path *path);
bool bk_bracket_path_is_end(const bk_bracket_tree *tree, const bk_bracket_path *path);

/// Gives a branch a place in `states`, if there is one left.
void bk_bracket_tree_state_take(bk_bracket_tree *tree, uint32_t node);

/// The lines that start between two keys, both included, may have another indentation.
void bk_bracket_tree_forget_leads(bk_bracket_tree *tree, uint32_t first, uint32_t last);

static inline uint32_t bk_bracket_item_kind(uint32_t item) {
    return item >> 12U;
}

static inline uint32_t bk_bracket_item_gap(uint32_t item) {
    return item & BK_BRACKET_GAP_MAX;
}

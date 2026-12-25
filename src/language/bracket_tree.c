#include "language/bracket_tree.h"

#include "base/arena.h"
#include "base/assert.h"
#include "base/memory.h"
#include "rules/bracket_kinds.h"
#include "rules/grammar.h"

#include <stdalign.h>
#include <stdbool.h>
#include <stddef.h>
#include <stdint.h>

#define TREE_LEAF_MIN (BK_BRACKET_LEAF_MAX / 2U)
#define TREE_BRANCH_MIN (BK_BRACKET_BRANCH_MAX / 2U)

_Static_assert(sizeof(bk_bracket_node) == BK_BRACKET_NODE_BYTES, "a node is eight lines of cache");
_Static_assert(BK_BRACKET_LEAF_MAX < BK_BRACKET_REST_NONE, "the rest of a leaf always fits");

// Every node but the last ones of each level is at least half full. The others are one for each
// level, and an edit wants one more for each level.
static uint32_t bracket_tree_nodes(uint32_t items_max) {
    BK_ASSERT(items_max > 0);
    BK_ASSERT(items_max <= BK_BRACKET_ITEMS_MAX);
    uint32_t count = items_max;
    uint32_t nodes = (2U * BK_BRACKET_LEVELS_MAX) + 1U;
    uint32_t each = TREE_LEAF_MIN;
    for (uint32_t level = 0; level < BK_BRACKET_LEVELS_MAX; level += 1) {
        count /= each;
        nodes += count;
        each = TREE_BRANCH_MIN;
    }
    BK_ASSERT(count == 0);
    return nodes;
}

bk_bracket_room bk_bracket_room_create(bk_arena *arena, uint32_t items_max) {
    BK_ASSERT(items_max > 0);
    BK_ASSERT(items_max <= BK_BRACKET_ITEMS_MAX);
    const uint32_t nodes_max = bracket_tree_nodes(items_max);
    // The ones that are no leaf. There are more nodes than leaves can be.
    const uint32_t states_max = nodes_max - (items_max / TREE_LEAF_MIN);
    return (bk_bracket_room){
        .nodes = bk_arena_take(arena, (uint64_t)sizeof(bk_bracket_node) * nodes_max, 64U),
        .states = bk_arena_take(
            arena, (uint64_t)sizeof(bk_bracket_state) * states_max, alignof(bk_bracket_state)),
        .nodes_max = nodes_max,
        .states_max = states_max,
    };
}

bk_bracket_tree bk_bracket_tree_create(
    bk_arena *arena, const bk_languages *languages, uint32_t items_max) {
    BK_ASSERT(languages != NULL);
    BK_ASSERT(items_max > 0);
    const uint64_t drafts = (uint64_t)BK_BRACKET_BRANCH_MAX * BK_BRACKET_LEAF_MAX;
    const bk_bracket_room room = bk_bracket_room_create(arena, items_max);
    return (bk_bracket_tree){
        .languages = languages,
        .nodes = room.nodes,
        .draft = bk_arena_take(arena, sizeof(bk_bracket_draft) * drafts, alignof(bk_bracket_draft)),
        .states = room.states,
        .states_max = room.states_max,
        .nodes_max = room.nodes_max,
    };
}

void bk_bracket_tree_grow(bk_bracket_tree *tree, const bk_bracket_room *room) {
    BK_ASSERT(room->nodes_max >= tree->nodes_max);
    BK_ASSERT(room->states_max >= tree->states_max);
    const uint64_t nodes_bytes = (uint64_t)sizeof(bk_bracket_node) * tree->nodes_top;
    const uint64_t states_bytes = (uint64_t)sizeof(bk_bracket_state) * tree->states_top;
    // The free ones too, as each one says which one is next.
    bk_memory_allow(tree->nodes, nodes_bytes);
    bk_memory_allow(tree->states, states_bytes);
    bk_memory_copy(room->nodes, tree->nodes, nodes_bytes);
    bk_memory_copy(room->states, tree->states, states_bytes);
    tree->nodes = room->nodes;
    tree->nodes_max = room->nodes_max;
    tree->states = room->states;
    tree->states_max = room->states_max;
    bk_memory_forbid(&tree->nodes[tree->nodes_top],
        (uint64_t)sizeof(bk_bracket_node) * (tree->nodes_max - tree->nodes_top));
    bk_memory_forbid(&tree->states[tree->states_top],
        (uint64_t)sizeof(bk_bracket_state) * (tree->states_max - tree->states_top));
    uint32_t node = tree->free_first;
    for (uint32_t left = tree->nodes_free; left > 0; left -= 1) {
        const uint32_t next = tree->nodes[node].lead;
        bk_memory_forbid(&tree->nodes[node], sizeof(bk_bracket_node));
        node = next;
    }
    uint32_t state = tree->states_free;
    while (state > 0) {
        const uint32_t next = tree->states[state - 1U].depth;
        bk_memory_forbid(&tree->states[state - 1U], sizeof(bk_bracket_state));
        state = next;
    }
}

// Nodes ------------------------------------------------------------------------------------------

static uint32_t bracket_tree_take(bk_bracket_tree *tree) {
    uint32_t node = tree->nodes_top;
    if (tree->nodes_free > 0) {
        node = tree->free_first;
        bk_memory_allow(&tree->nodes[node], sizeof(bk_bracket_node));
        tree->free_first = tree->nodes[node].lead;
        tree->nodes_free -= 1;
    } else {
        tree->nodes_top += 1;
        bk_memory_allow(&tree->nodes[node], sizeof(bk_bracket_node));
    }
    bk_memory_undefined(&tree->nodes[node], sizeof(bk_bracket_node));
    BK_ASSERT(node < tree->nodes_max);
    BK_ASSERT(tree->nodes_top <= tree->nodes_max);
    tree->nodes[node].count = 0;
    tree->nodes[node].is_rest_known = false;
    tree->nodes[node].lead = BK_BRACKET_LEAD_UNKNOWN;
    tree->nodes[node].state = 0;
    return node;
}

void bk_bracket_tree_state_take(bk_bracket_tree *tree, uint32_t node) {
    BK_ASSERT(node < tree->nodes_top);
    BK_ASSERT(tree->nodes[node].state == 0);
    uint32_t place = tree->states_free;
    if (place > 0) {
        bk_memory_allow(&tree->states[place - 1U], sizeof(bk_bracket_state));
        tree->states_free = tree->states[place - 1U].depth;
    } else {
        if (tree->states_top == tree->states_max) return;
        tree->states_top += 1;
        place = tree->states_top;
        bk_memory_allow(&tree->states[place - 1U], sizeof(bk_bracket_state));
    }
    bk_memory_undefined(&tree->states[place - 1U], sizeof(bk_bracket_state));
    tree->states[place - 1U].is_known = false;
    tree->states[place - 1U].is_lost = false;
    tree->nodes[node].state = place;
}

static void bracket_tree_give(bk_bracket_tree *tree, uint32_t node) {
    BK_ASSERT(node < tree->nodes_top);
    BK_ASSERT(tree->nodes_free < tree->nodes_top);
    const uint32_t state = tree->nodes[node].state;
    if (state > 0) {
        tree->states[state - 1U].depth = tree->states_free;
        tree->states_free = state;
        tree->nodes[node].state = 0;
        bk_memory_forbid(&tree->states[state - 1U], sizeof(bk_bracket_state));
    }
    tree->nodes[node].lead = tree->free_first;
    tree->free_first = node;
    tree->nodes_free += 1;
    bk_memory_forbid(&tree->nodes[node], sizeof(bk_bracket_node));
}

void bk_bracket_tree_clear(bk_bracket_tree *tree) {
    BK_ASSERT(tree->nodes != NULL);
    BK_ASSERT(tree->nodes_max > 0);
    tree->nodes_top = 0;
    tree->nodes_free = 0;
    tree->states_top = 0;
    tree->states_free = 0;
    tree->levels = 1;
    tree->size = 0;
    tree->near.key = 0;
    tree->is_cut = false;
    bk_memory_forbid(tree->nodes, (uint64_t)sizeof(bk_bracket_node) * tree->nodes_max);
    bk_memory_forbid(tree->states, (uint64_t)sizeof(bk_bracket_state) * tree->states_max);
    tree->root = bracket_tree_take(tree);
    tree->nodes[tree->root].lead = BK_BRACKET_LEAD_NONE;
}

// Paths ------------------------------------------------------------------------------------------

const bk_bracket_node *bk_bracket_path_leaf(
    const bk_bracket_tree *tree, const bk_bracket_path *path) {
    BK_ASSERT(tree->levels > 0);
    BK_ASSERT(path->nodes[0] == tree->root);
    return &tree->nodes[path->nodes[tree->levels - 1U]];
}

// Only the last leaf has an end to be at: in the others, the next item is in the next leaf.
bool bk_bracket_path_is_end(const bk_bracket_tree *tree, const bk_bracket_path *path) {
    BK_ASSERT(tree->levels > 0);
    BK_ASSERT(tree->levels <= BK_BRACKET_LEVELS_MAX);
    const uint32_t at = path->at[tree->levels - 1U];
    const bk_bracket_node *leaf = bk_bracket_path_leaf(tree, path);
    BK_ASSERT(at <= leaf->count);
    BK_ASSERT(at < leaf->count || path->before == tree->size);
    return at == leaf->count;
}

bk_bracket_path bk_bracket_tree_seek(const bk_bracket_tree *tree, uint32_t key) {
    BK_ASSERT(tree->levels > 0);
    bk_bracket_path path = {.before = 0};
    uint32_t node = tree->root;
    for (uint32_t level = 0; level + 1U < tree->levels; level += 1) {
        const bk_bracket_node *own = &tree->nodes[node];
        const bk_bracket_branch *branch = &own->of.branch;
        uint32_t child = 0;
        while (child + 1U < own->count && path.before + branch->sizes[child] < key) {
            path.before += branch->sizes[child];
            child += 1;
        }
        path.nodes[level] = node;
        path.at[level] = child;
        node = branch->children[child];
    }
    const bk_bracket_node *leaf = &tree->nodes[node];
    uint32_t at = 0;
    while (at < leaf->count && path.before + bk_bracket_item_gap(leaf->of.leaf.items[at]) < key) {
        path.before += bk_bracket_item_gap(leaf->of.leaf.items[at]);
        at += 1;
    }
    path.nodes[tree->levels - 1U] = node;
    path.at[tree->levels - 1U] = at;
    BK_ASSERT(path.before < key || path.before == 0);
    return path;
}

void bk_bracket_path_next(const bk_bracket_tree *tree, bk_bracket_path *path) {
    BK_ASSERT(!bk_bracket_path_is_end(tree, path));
    const uint32_t last = tree->levels - 1U;
    const bk_bracket_node *leaf = &tree->nodes[path->nodes[last]];
    path->before += bk_bracket_item_gap(leaf->of.leaf.items[path->at[last]]);
    path->at[last] += 1;
    if (path->at[last] < leaf->count) return;
    // The first item of the next leaf, if there is one.
    uint32_t level = last;
    while (level > 0 && path->at[level - 1U] + 1U == tree->nodes[path->nodes[level - 1U]].count) {
        level -= 1;
    }
    if (level == 0) return;
    path->at[level - 1U] += 1;
    for (; level <= last; level += 1) {
        const bk_bracket_node *above = &tree->nodes[path->nodes[level - 1U]];
        path->nodes[level] = above->of.branch.children[path->at[level - 1U]];
        path->at[level] = 0;
    }
    BK_ASSERT(path->before < tree->size);
}

// What the nodes of a path know is not true any more.
static void bracket_tree_stale(bk_bracket_tree *tree, const bk_bracket_path *path, bool with_lead) {
    BK_ASSERT(tree->levels <= BK_BRACKET_LEVELS_MAX);
    BK_ASSERT(path->nodes[0] == tree->root);
    for (uint32_t level = 0; level < tree->levels; level += 1) {
        bk_bracket_node *node = &tree->nodes[path->nodes[level]];
        if (with_lead) {
            node->lead = BK_BRACKET_LEAD_UNKNOWN;
        } else {
            node->is_rest_known = false;
        }
    }
}

// The leaf of the path grows or shrinks. The sum may wrap, to go down.
static void bracket_tree_grow(bk_bracket_tree *tree, const bk_bracket_path *path, uint32_t more) {
    BK_ASSERT(tree->levels > 0);
    BK_ASSERT(path->nodes[0] == tree->root);
    for (uint32_t level = 0; level + 1U < tree->levels; level += 1) {
        tree->nodes[path->nodes[level]].of.branch.sizes[path->at[level]] += more;
    }
    tree->size += more;
}

// An item moves away from the one before it, and what is after it goes with it. The branches above
// it say where their open brackets are from their start.
static void bracket_tree_move_states(
    bk_bracket_tree *tree, const bk_bracket_path *path, uint32_t key, uint32_t more) {
    BK_ASSERT(key > path->before);
    BK_ASSERT(path->nodes[0] == tree->root);
    uint32_t start = 0;
    for (uint32_t level = 0; level + 1U < tree->levels; level += 1) {
        const bk_bracket_node *node = &tree->nodes[path->nodes[level]];
        bk_bracket_state *state = node->state > 0 ? &tree->states[node->state - 1U] : NULL;
        const uint32_t left = state != NULL && state->is_known ? state->left : 0;
        for (uint32_t index = 0; index < left; index += 1) {
            if (state->left_keys[index] >= key - start) state->left_keys[index] += more;
        }
        for (uint32_t child = 0; child < path->at[level]; child += 1) {
            start += node->of.branch.sizes[child];
        }
    }
}

static void bracket_tree_gap(bk_bracket_tree *tree, const bk_bracket_path *path, uint32_t gap) {
    BK_ASSERT(gap > 0);
    BK_ASSERT(gap <= BK_BRACKET_GAP_MAX);
    BK_ASSERT(tree->levels > 0);
    BK_ASSERT(tree->levels <= BK_BRACKET_LEVELS_MAX);
    const uint32_t last = tree->levels - 1U;
    uint32_t *item = &tree->nodes[path->nodes[last]].of.leaf.items[path->at[last]];
    const uint32_t before = bk_bracket_item_gap(*item);
    if (before == gap) return;
    *item = (*item - before) | gap;
    bracket_tree_move_states(tree, path, path->before + before, gap - before);
    bracket_tree_grow(tree, path, gap - before);
}

// Putting one in ---------------------------------------------------------------------------------

static void bracket_tree_move(bk_bracket_tree *tree, bool is_leaf, bk_bracket_node *to,
    bk_bracket_node *from, uint32_t count) {
    BK_ASSERT(count <= from->count);
    BK_ASSERT(tree->nodes_top > 1);
    // The last ones of `from` go before the first ones of `to`.
    const uint32_t first = from->count - count;
    for (uint32_t index = to->count; index > 0; index -= 1) {
        const uint32_t at = index - 1U;
        if (is_leaf) {
            to->of.leaf.items[at + count] = to->of.leaf.items[at];
        } else {
            to->of.branch.children[at + count] = to->of.branch.children[at];
            to->of.branch.sizes[at + count] = to->of.branch.sizes[at];
        }
    }
    for (uint32_t index = 0; index < count; index += 1) {
        if (is_leaf) {
            to->of.leaf.items[index] = from->of.leaf.items[first + index];
        } else {
            to->of.branch.children[index] = from->of.branch.children[first + index];
            to->of.branch.sizes[index] = from->of.branch.sizes[first + index];
        }
    }
    from->count = (uint8_t)first;
    to->count = (uint8_t)(to->count + count);
}

static uint32_t bracket_tree_sum(const bk_bracket_node *node, bool is_leaf) {
    uint32_t sum = 0;
    BK_ASSERT(node->count <= BK_BRACKET_LEAF_MAX);
    BK_ASSERT(is_leaf || node->count <= BK_BRACKET_BRANCH_MAX);
    for (uint32_t index = 0; index < node->count; index += 1) {
        sum += is_leaf ? bk_bracket_item_gap(node->of.leaf.items[index])
                       : node->of.branch.sizes[index];
    }
    return sum;
}

static void bracket_tree_child_add(
    bk_bracket_node *parent, uint32_t at, uint32_t child, uint32_t size) {
    BK_ASSERT(parent->count < BK_BRACKET_BRANCH_MAX);
    BK_ASSERT(at <= parent->count);
    bk_bracket_branch *branch = &parent->of.branch;
    for (uint32_t index = parent->count; index > at; index -= 1) {
        branch->children[index] = branch->children[index - 1U];
        branch->sizes[index] = branch->sizes[index - 1U];
    }
    branch->children[at] = child;
    branch->sizes[at] = size;
    parent->count += 1;
}

static void bracket_tree_child_remove(bk_bracket_node *parent, uint32_t at) {
    BK_ASSERT(parent->count <= BK_BRACKET_BRANCH_MAX);
    BK_ASSERT(at < parent->count);
    bk_bracket_branch *branch = &parent->of.branch;
    for (uint32_t index = at + 1U; index < parent->count; index += 1) {
        branch->children[index - 1U] = branch->children[index];
        branch->sizes[index - 1U] = branch->sizes[index];
    }
    parent->count -= 1;
}

// A full node becomes two, under a parent with room. At the end of the tree the first one keeps
// all that it can: that is how a text that is read for the first time fills its nodes.
static void bracket_tree_split(
    bk_bracket_tree *tree, bk_bracket_path *path, uint32_t level, bool is_end) {
    BK_ASSERT(level > 0);
    BK_ASSERT(level < tree->levels);
    const bool is_leaf = level + 1U == tree->levels;
    const uint32_t right = bracket_tree_take(tree);
    bk_bracket_node *node = &tree->nodes[path->nodes[level]];
    bk_bracket_node *other = &tree->nodes[right];
    bk_bracket_node *parent = &tree->nodes[path->nodes[level - 1U]];
    uint32_t moved = node->count / 2U;
    if (is_end) moved = is_leaf ? 0U : 1U;
    if (moved > 0) {
        bracket_tree_move(tree, is_leaf, other, node, moved);
        node->lead = BK_BRACKET_LEAD_UNKNOWN;
    } else {
        other->lead = BK_BRACKET_LEAD_NONE; // It has nothing yet.
    }
    node->is_rest_known = false;
    const uint32_t size = bracket_tree_sum(other, is_leaf);
    const uint32_t at = path->at[level - 1U];
    parent->of.branch.sizes[at] -= size;
    bracket_tree_child_add(parent, at + 1U, right, size);
    if (path->at[level] < node->count) return;
    path->at[level] -= node->count;
    path->nodes[level] = right;
    path->at[level - 1U] += 1;
}

// Makes room in the leaf of a path, which goes on being the way to the same place.
static void bracket_tree_split_all(bk_bracket_tree *tree, bk_bracket_path *path) {
    const bool is_end = bk_bracket_path_is_end(tree, path);
    BK_ASSERT(bk_bracket_path_leaf(tree, path)->count == BK_BRACKET_LEAF_MAX);
    uint32_t level = tree->levels - 1U; // The first one, from below, whose parent has room.
    while (level > 0 && tree->nodes[path->nodes[level - 1U]].count == BK_BRACKET_BRANCH_MAX) {
        level -= 1;
    }
    if (level == 0) {
        BK_ASSERT(tree->levels < BK_BRACKET_LEVELS_MAX);
        const uint32_t root = bracket_tree_take(tree);
        tree->nodes[root].lead = tree->nodes[tree->root].lead;
        bracket_tree_child_add(&tree->nodes[root], 0, tree->root, tree->size);
        for (uint32_t index = tree->levels; index > 0; index -= 1) {
            path->nodes[index] = path->nodes[index - 1U];
            path->at[index] = path->at[index - 1U];
        }
        path->nodes[0] = root;
        path->at[0] = 0;
        tree->root = root;
        tree->levels += 1;
        level = 1;
    }
    for (; level < tree->levels; level += 1) bracket_tree_split(tree, path, level, is_end);
}

// Puts an item before the one of the path. The gap of that one stays as it was.
static void bracket_tree_insert(
    bk_bracket_tree *tree, bk_bracket_path *path, uint32_t item, uint32_t lead) {
    BK_ASSERT(bk_bracket_item_gap(item) > 0);
    const bool is_end = bk_bracket_path_is_end(tree, path);
    if (bk_bracket_path_leaf(tree, path)->count == BK_BRACKET_LEAF_MAX) {
        bracket_tree_split_all(tree, path);
    }
    const uint32_t last = tree->levels - 1U;
    bk_bracket_node *leaf = &tree->nodes[path->nodes[last]];
    BK_ASSERT(leaf->count < BK_BRACKET_LEAF_MAX);
    for (uint32_t index = leaf->count; index > path->at[last]; index -= 1) {
        leaf->of.leaf.items[index] = leaf->of.leaf.items[index - 1U];
    }
    leaf->of.leaf.items[path->at[last]] = item;
    leaf->count += 1;
    bracket_tree_grow(tree, path, bk_bracket_item_gap(item));
    bracket_tree_stale(tree, path, false);
    // Only at the end of the tree a leaf reaches lines that it did not have.
    for (uint32_t level = 0; level < tree->levels && is_end; level += 1) {
        bk_bracket_node *node = &tree->nodes[path->nodes[level]];
        if (lead == BK_BRACKET_LEAD_UNKNOWN) node->lead = lead;
        if (node->lead != BK_BRACKET_LEAD_UNKNOWN && lead < node->lead) node->lead = lead;
    }
}

// Taking them out --------------------------------------------------------------------------------

// The first ones of a node go to the end of the one before it, up to `goal` there.
static void bracket_tree_move_back(bk_bracket_tree *tree, bool is_leaf, bk_bracket_node *one,
    bk_bracket_node *other, uint32_t goal) {
    BK_ASSERT(one->count <= goal);
    BK_ASSERT(goal - one->count <= other->count);
    // The other one is written again from a copy, with those that stay.
    const uint32_t back = other->count - (goal - one->count);
    bk_bracket_node both = *other;
    for (uint32_t index = 0; index < goal - one->count; index += 1) {
        if (is_leaf) {
            one->of.leaf.items[one->count + index] = both.of.leaf.items[index];
        } else {
            one->of.branch.children[one->count + index] = both.of.branch.children[index];
            one->of.branch.sizes[one->count + index] = both.of.branch.sizes[index];
        }
    }
    one->count = (uint8_t)goal;
    other->count = 0;
    bracket_tree_move(tree, is_leaf, other, &both, back);
}

// A node with too few takes some from the one beside it, or both become one.
static void bracket_tree_join(bk_bracket_tree *tree, bk_bracket_path *path, uint32_t level) {
    BK_ASSERT(level > 0);
    const bool is_leaf = level + 1U == tree->levels;
    bk_bracket_node *parent = &tree->nodes[path->nodes[level - 1U]];
    BK_ASSERT(parent->count > 1);
    const uint32_t at = path->at[level - 1U];
    const uint32_t left = at > 0 ? at - 1U : at;
    const uint32_t right_node = parent->of.branch.children[left + 1U];
    bk_bracket_node *one = &tree->nodes[parent->of.branch.children[left]];
    bk_bracket_node *other = &tree->nodes[right_node];
    const uint32_t count = (uint32_t)one->count + other->count;
    const uint32_t max = is_leaf ? BK_BRACKET_LEAF_MAX : BK_BRACKET_BRANCH_MAX;
    const uint32_t size = parent->of.branch.sizes[left] + parent->of.branch.sizes[left + 1U];
    one->is_rest_known = false;
    other->is_rest_known = false;
    one->lead = BK_BRACKET_LEAD_UNKNOWN;
    other->lead = BK_BRACKET_LEAD_UNKNOWN;
    if (count > max) {
        const uint32_t goal = count / 2U;
        if (one->count > goal) {
            bracket_tree_move(tree, is_leaf, other, one, one->count - goal);
        } else {
            bracket_tree_move_back(tree, is_leaf, one, other, goal);
        }
        parent->of.branch.sizes[left + 1U] = bracket_tree_sum(other, is_leaf);
        parent->of.branch.sizes[left] = size - parent->of.branch.sizes[left + 1U];
        return;
    }
    bracket_tree_move(tree, is_leaf, other, one, one->count);
    const uint32_t state = one->state;
    *one = *other;
    one->state = state;
    parent->of.branch.sizes[left] = size;
    bracket_tree_child_remove(parent, left + 1U);
    bracket_tree_give(tree, right_node);
}

// After items went out of the leaf of a path: each node but the last ones is half full again. The
// path is no use after this.
static void bracket_tree_fix(bk_bracket_tree *tree, bk_bracket_path *path) {
    BK_ASSERT(tree->levels > 0);
    BK_ASSERT(path->nodes[0] == tree->root);
    for (uint32_t level = tree->levels - 1U; level > 0; level -= 1) {
        const uint32_t node = path->nodes[level];
        const uint32_t count = tree->nodes[node].count;
        bk_bracket_node *parent = &tree->nodes[path->nodes[level - 1U]];
        if (count == 0) {
            bracket_tree_child_remove(parent, path->at[level - 1U]);
            bracket_tree_give(tree, node);
            continue;
        }
        const uint32_t min = level + 1U == tree->levels ? TREE_LEAF_MIN : TREE_BRANCH_MIN;
        bool is_last = true;
        for (uint32_t above = 0; above < level; above += 1) {
            const uint32_t siblings = tree->nodes[path->nodes[above]].count;
            is_last = is_last && path->at[above] + 1U == siblings;
        }
        if (count < min && !is_last) bracket_tree_join(tree, path, level);
    }
    while (tree->levels > 1 && tree->nodes[tree->root].count == 1) {
        const uint32_t root = tree->root;
        tree->root = tree->nodes[root].of.branch.children[0];
        tree->levels -= 1;
        bracket_tree_give(tree, root);
    }
    if (tree->levels > 1 && tree->nodes[tree->root].count == 0) {
        const bool is_cut = tree->is_cut;
        bk_bracket_tree_clear(tree);
        tree->is_cut = is_cut;
    }
}

// Takes out some items of the leaf of a path, which is no use after this.
static void bracket_tree_remove(bk_bracket_tree *tree, bk_bracket_path *path, uint32_t count) {
    const uint32_t last = tree->levels - 1U;
    bk_bracket_node *leaf = &tree->nodes[path->nodes[last]];
    const uint32_t at = path->at[last];
    BK_ASSERT(count > 0);
    BK_ASSERT(at + count <= leaf->count);
    uint32_t size = 0;
    for (uint32_t index = at; index < leaf->count; index += 1) {
        if (index < at + count) {
            size += bk_bracket_item_gap(leaf->of.leaf.items[index]);
        } else {
            leaf->of.leaf.items[index - count] = leaf->of.leaf.items[index];
        }
    }
    leaf->count = (uint8_t)(leaf->count - count);
    bracket_tree_grow(tree, path, 0U - size);
    bracket_tree_stale(tree, path, false);
    if (at == leaf->count) {
        // Its last lines are now of the next leaf.
        bracket_tree_stale(tree, path, true);
        bk_bracket_path next = *path;
        uint32_t level = last;
        while (level > 0 && next.at[level - 1U] + 1U == tree->nodes[next.nodes[level - 1U]].count) {
            level -= 1;
        }
        if (level > 0) next.at[level - 1U] += 1;
        for (; level > 0 && level <= last; level += 1) {
            const bk_bracket_node *above = &tree->nodes[next.nodes[level - 1U]];
            next.nodes[level] = above->of.branch.children[next.at[level - 1U]];
            next.at[level] = 0;
        }
        bracket_tree_stale(tree, &next, true);
    }
    bracket_tree_fix(tree, path);
}

// Edits ------------------------------------------------------------------------------------------

bk_bracket_edit bk_bracket_tree_begin(bk_bracket_tree *tree, uint32_t key_first, uint32_t end_old) {
    BK_ASSERT(key_first > 0);
    BK_ASSERT(key_first <= end_old);
    if (key_first < tree->near.key) tree->near.key = 0;
    const bk_bracket_path path = bk_bracket_tree_seek(tree, key_first);
    return (bk_bracket_edit){
        .tree = tree, .path = path, .key = path.before, .key_old = path.before, .end_old = end_old};
}

// An edit may want a new node in each level, and one more above.
static bool bracket_tree_room(bk_bracket_edit *edit) {
    bk_bracket_tree *tree = edit->tree;
    for (;;) {
        const uint32_t left = tree->nodes_max - tree->nodes_top + tree->nodes_free;
        BK_ASSERT(left <= tree->nodes_max);
        if (left > tree->levels) return true;
        bk_bracket_path last = bk_bracket_tree_seek(tree, UINT32_MAX);
        BK_ASSERT(bk_bracket_path_is_end(tree, &last));
        BK_ASSERT(tree->levels > 0);
        BK_ASSERT(tree->levels <= BK_BRACKET_LEVELS_MAX);
        const uint32_t level = tree->levels - 1U;
        tree->is_cut = true;
        if (last.nodes[level] == edit->path.nodes[level]) return false;
        const uint32_t count = last.at[level];
        last.at[level] = 0;
        bracket_tree_remove(tree, &last, count);
        edit->path = bk_bracket_tree_seek(tree, edit->key + 1U);
    }
}

static bool bracket_tree_put_one(bk_bracket_edit *edit, const bk_bracket_put *put) {
    bk_bracket_tree *tree = edit->tree;
    BK_ASSERT(put->key > edit->key);
    BK_ASSERT(put->key - edit->key <= BK_BRACKET_GAP_MAX);
    const uint32_t gap = put->key - edit->key;
    if (!bk_bracket_path_is_end(tree, &edit->path)) {
        const uint32_t last = tree->levels - 1U;
        const uint32_t item =
            bk_bracket_path_leaf(tree, &edit->path)->of.leaf.items[edit->path.at[last]];
        const uint32_t key_old = edit->key_old + bk_bracket_item_gap(item);
        if (key_old < edit->end_old && bk_bracket_item_kind(item) == put->kind) {
            bracket_tree_gap(tree, &edit->path, gap);
            edit->key = put->key;
            edit->key_old = key_old;
            bk_bracket_path_next(tree, &edit->path);
            BK_ASSERT(edit->path.before == put->key);
            return true;
        }
    }
    if (!bracket_tree_room(edit)) return false;
    bracket_tree_insert(tree, &edit->path, (put->kind << 12U) | gap, put->lead);
    edit->key = put->key;
    edit->path = bk_bracket_tree_seek(tree, put->key + 1U);
    return true;
}

// Items without a bracket, until a key is close enough.
static bool bracket_tree_fill(bk_bracket_edit *edit, uint32_t key, uint32_t lead) {
    BK_ASSERT(key > edit->key);
    BK_ASSERT(edit->tree->levels > 0);
    while (key - edit->key > BK_BRACKET_GAP_MAX) {
        // The lines in the middle are not told one by one.
        const bk_bracket_put put = {.key = edit->key + BK_BRACKET_GAP_MAX,
            .kind = BK_BRACKET_NONE,
            .lead = lead == BK_BRACKET_LEAD_NONE ? lead : BK_BRACKET_LEAD_UNKNOWN};
        if (!bracket_tree_put_one(edit, &put)) return false;
    }
    return true;
}

void bk_bracket_tree_cut(bk_bracket_tree *tree, uint32_t key) {
    BK_ASSERT(key > 0);
    BK_ASSERT(tree->levels > 0);
    // From the last leaf to the first one: what is left never moves.
    while (tree->size >= key) {
        bk_bracket_path path = bk_bracket_tree_seek(tree, UINT32_MAX);
        const uint32_t last = tree->levels - 1U;
        const bk_bracket_node *leaf = bk_bracket_path_leaf(tree, &path);
        BK_ASSERT(path.at[last] == leaf->count);
        uint32_t at = leaf->count;
        while (at > 0 && path.before >= key) {
            at -= 1;
            path.before -= bk_bracket_item_gap(leaf->of.leaf.items[at]);
        }
        path.at[last] = at;
        bracket_tree_remove(tree, &path, leaf->count - at);
    }
}

// The edit is over before its time. What it did not look at has the gaps of the old text, so
// nobody can say where it is.
static bool bracket_tree_give_up(bk_bracket_edit *edit) {
    BK_ASSERT(edit->tree->is_cut);
    bk_bracket_tree_cut(edit->tree, edit->key + 1U);
    BK_ASSERT(edit->tree->size <= edit->key);
    return false;
}

bool bk_bracket_tree_put(bk_bracket_edit *edit, const bk_bracket_put *put) {
    BK_ASSERT(put->key > edit->key);
    BK_ASSERT(edit->tree != NULL);
    if (!bracket_tree_fill(edit, put->key, put->lead)) return bracket_tree_give_up(edit);
    return bracket_tree_put_one(edit, put) || bracket_tree_give_up(edit);
}

bool bk_bracket_tree_end(bk_bracket_edit *edit, uint32_t end_new) {
    bk_bracket_tree *tree = edit->tree;
    BK_ASSERT(end_new > edit->key);
    uint32_t next_old = 0;
    while (!bk_bracket_path_is_end(tree, &edit->path)) {
        const bk_bracket_node *leaf = bk_bracket_path_leaf(tree, &edit->path);
        const uint32_t first = edit->path.at[tree->levels - 1U];
        uint32_t at = first;
        next_old = edit->key_old + bk_bracket_item_gap(leaf->of.leaf.items[at]);
        while (at < leaf->count && next_old < edit->end_old) {
            edit->key_old = next_old;
            at += 1;
            if (at < leaf->count) next_old += bk_bracket_item_gap(leaf->of.leaf.items[at]);
        }
        if (at == first) break;
        bracket_tree_remove(tree, &edit->path, at - first);
        edit->path = bk_bracket_tree_seek(tree, edit->key + 1U);
    }
    if (bk_bracket_path_is_end(tree, &edit->path)) return true;
    BK_ASSERT(next_old >= edit->end_old);
    const uint32_t key = next_old - edit->end_old + end_new;
    edit->end_old = 0; // None of the old ones is looked at from now on.
    if (!bracket_tree_fill(edit, key, BK_BRACKET_LEAD_UNKNOWN)) return bracket_tree_give_up(edit);
    if (bk_bracket_path_is_end(tree, &edit->path)) return true; // It went to make room.
    bracket_tree_gap(tree, &edit->path, key - edit->key);
    return true;
}

void bk_bracket_tree_forget_leads(bk_bracket_tree *tree, uint32_t first, uint32_t last) {
    BK_ASSERT(first > 0);
    BK_ASSERT(first <= last);
    uint32_t key = first;
    while (key <= last) {
        const bk_bracket_path path = bk_bracket_tree_seek(tree, key);
        if (bk_bracket_path_is_end(tree, &path)) return;
        bracket_tree_stale(tree, &path, true);
        const bk_bracket_node *leaf = bk_bracket_path_leaf(tree, &path);
        uint32_t end = path.before;
        for (uint32_t at = path.at[tree->levels - 1U]; at < leaf->count; at += 1) {
            end += bk_bracket_item_gap(leaf->of.leaf.items[at]);
        }
        BK_ASSERT(end >= key);
        key = end + 1U;
    }
}

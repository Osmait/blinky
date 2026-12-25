#include "base/tree.h"

#include "base/assert.h"
#include "base/tree_nodes.h"

#include <stdbool.h>
#include <stddef.h>
#include <stdint.h>

// A node with fewer items than this shares with its neighbour, except at the root.
#define TREE_ITEMS_MIN (BK_TREE_NODE_ITEMS_MAX / 3U)

// One or two items that take the place of one, on the way up.
typedef struct tree_pair {
    uint32_t count;
    bk_tree_item items[2];
} tree_pair;

typedef struct tree_path {
    uint32_t count;
    uint32_t nodes[BK_TREE_HEIGHT_MAX];
    uint32_t at[BK_TREE_HEIGHT_MAX];
} tree_path;

typedef struct tree_halves {
    uint32_t left;
    uint32_t right;
} tree_halves;

// The items of a node while its tree is being cut, and which one has the cut inside.
typedef struct tree_level {
    bk_tree_run run;
    uint32_t at;
} tree_level;

bk_tree_sums bk_tree_sums_add(const bk_tree_sums *left, const bk_tree_sums *right) {
    bk_tree_sums added = {.of = {0}};
    for (uint32_t sum = 0; sum < BK_TREE_SUMS; sum += 1) {
        BK_ASSERT(left->of[sum] <= UINT32_MAX - right->of[sum]);
        added.of[sum] = left->of[sum] + right->of[sum];
    }
    return added;
}

bk_tree_sums bk_tree_sums_subtract(const bk_tree_sums *whole, const bk_tree_sums *part) {
    bk_tree_sums rest = {.of = {0}};
    for (uint32_t sum = 0; sum < BK_TREE_SUMS; sum += 1) {
        BK_ASSERT(part->of[sum] <= whole->of[sum]);
        rest.of[sum] = whole->of[sum] - part->of[sum];
    }
    return rest;
}

bk_tree_sums bk_tree_total(const bk_tree_nodes *nodes, uint32_t root) {
    BK_ASSERT(nodes != NULL);
    if (root == BK_TREE_NONE) return (bk_tree_sums){.of = {0}};
    return bk_tree_node_total(bk_tree_node_at(nodes, root));
}

uint32_t bk_tree_size(const bk_tree_nodes *nodes, uint32_t root) {
    BK_ASSERT(nodes != NULL);
    if (root == BK_TREE_NONE) return 0;
    return bk_tree_node_size(bk_tree_node_at(nodes, root));
}

// Which child has the goal inside. Adds to `before` what the ones on its left have.
static uint32_t tree_child(
    const bk_tree_node *node, const bk_tree_goal *goal, bk_tree_sums *before) {
    BK_ASSERT(node->count > 0);
    BK_ASSERT(goal->target < UINT32_MAX);
    const uint32_t *sums = node->sums[goal->sum];
    const uint32_t reach = goal->ends_inside ? goal->target : goal->target + 1U;
    const uint32_t last = node->count - 1U;
    uint32_t position = before->of[goal->sum];
    uint32_t child = 0;
    while (child < last && position + sums[child] < reach) {
        position += sums[child];
        child += 1;
    }
    // Nothing is on the left of the first one.
    if (child == 0) return child;
    const bk_tree_sums left = bk_tree_node_before(node, child);
    *before = bk_tree_sums_add(before, &left);
    return child;
}

bk_tree_found bk_tree_find(const bk_tree_nodes *nodes, uint32_t root, const bk_tree_goal *goal) {
    BK_ASSERT(root != BK_TREE_NONE);
    BK_ASSERT(goal->sum < BK_TREE_SUMS);
    bk_tree_found found = {.before = {.of = {0}}};
    const bk_tree_node *node = bk_tree_node_at(nodes, root);
    BK_ASSERT(node->level < BK_TREE_HEIGHT_MAX);
    for (uint32_t level = node->level; level > 0; level -= 1) {
        BK_ASSERT(node->level == level);
        node = bk_tree_node_at(nodes, node->slots[tree_child(node, goal, &found.before)]);
    }
    found.item = bk_tree_node_item(node, tree_child(node, goal, &found.before));
    return found;
}

bk_tree_spot bk_tree_find_spot(
    const bk_tree_nodes *nodes, uint32_t root, uint32_t target, bool ends_inside) {
    BK_ASSERT(root != BK_TREE_NONE);
    BK_ASSERT(target < UINT32_MAX);
    const uint32_t reach = ends_inside ? target : target + 1U;
    const bk_tree_node *node = bk_tree_node_at(nodes, root);
    uint32_t start = 0;
    for (uint32_t step = 0; step < BK_TREE_HEIGHT_MAX; step += 1) {
        const uint32_t last = node->count - 1U;
        BK_ASSERT(last < BK_TREE_NODE_ITEMS_MAX);
        uint32_t at = 0;
        while (at < last && start + node->sums[0][at] < reach) {
            start += node->sums[0][at];
            at += 1;
        }
        if (node->level == 0) {
            return (bk_tree_spot){.slot = node->slots[at],
                .start = start,
                .size = node->sums[0][at],
                .at = at,
                .leaf = node};
        }
        node = bk_tree_node_at(nodes, node->slots[at]);
    }
    BK_ASSERT(false);
    return (bk_tree_spot){.slot = BK_TREE_NONE};
}

const bk_tree_node *bk_tree_leaf(
    const bk_tree_nodes *nodes, uint32_t root, uint32_t target, bk_tree_sums *before) {
    BK_ASSERT(root != BK_TREE_NONE);
    const bk_tree_goal goal = {.sum = 0, .target = target, .ends_inside = false};
    const bk_tree_node *node = bk_tree_node_at(nodes, root);
    BK_ASSERT(node->level < BK_TREE_HEIGHT_MAX);
    *before = (bk_tree_sums){.of = {0}};
    for (uint32_t level = node->level; level > 0; level -= 1) {
        node = bk_tree_node_at(nodes, node->slots[tree_child(node, &goal, before)]);
    }
    return node;
}

bk_tree_counts bk_tree_count(const bk_tree_nodes *nodes, uint32_t root) {
    bk_tree_counts counts = {.items = 0, .leaves = 0, .nodes = 0};
    if (root == BK_TREE_NONE) return counts;
    // Each turn goes down to one child or up once.
    uint32_t path[BK_TREE_HEIGHT_MAX];
    uint32_t at[BK_TREE_HEIGHT_MAX];
    uint32_t depth = 1;
    // What is under a node that has several owners is of all of them.
    uint32_t depth_own = bk_tree_node_at(nodes, root)->references == 1 ? 1U : 0U;
    path[0] = root;
    at[0] = 0;
    counts.nodes = 1;
    counts.own = depth_own;
    while (depth > 0) {
        const bk_tree_node *node = bk_tree_node_at(nodes, path[depth - 1U]);
        BK_ASSERT(node->count > 0);
        if (node->level == 0) {
            counts.items += node->count;
            counts.leaves += 1;
        }
        if (node->level == 0 || at[depth - 1U] == node->count) {
            depth -= 1;
            if (depth_own > depth) depth_own = depth;
            continue;
        }
        BK_ASSERT(depth < BK_TREE_HEIGHT_MAX);
        path[depth] = node->slots[at[depth - 1U]];
        at[depth - 1U] += 1;
        at[depth] = 0;
        if (depth_own == depth && bk_tree_node_at(nodes, path[depth])->references == 1) {
            depth_own += 1;
            counts.own += 1;
        }
        depth += 1;
        counts.nodes += 1;
    }
    BK_ASSERT(counts.leaves <= counts.nodes);
    BK_ASSERT(counts.own <= counts.nodes);
    return counts;
}

static uint32_t tree_height(const bk_tree_nodes *nodes, uint32_t root) {
    if (root == BK_TREE_NONE) return 0;
    const uint32_t height = bk_tree_node_at(nodes, root)->level + 1U;
    BK_ASSERT(height > 0);
    BK_ASSERT(height <= BK_TREE_HEIGHT_MAX);
    return height;
}

uint32_t bk_tree_nodes_needed_at(uint32_t height) {
    BK_ASSERT(height <= BK_TREE_HEIGHT_MAX); // Zero is an empty tree.
    return 8U + (6U * (height + 1U));
}

uint32_t bk_tree_nodes_needed(const bk_tree_nodes *nodes, uint32_t root, uint32_t added) {
    BK_ASSERT(nodes != NULL);
    const uint32_t height_root = tree_height(nodes, root);
    const uint32_t height_added = tree_height(nodes, added);
    const uint32_t height = height_root > height_added ? height_root : height_added;
    return bk_tree_nodes_needed_at(height);
}

static void run_add(bk_tree_run *run, const bk_tree_item *item) {
    BK_ASSERT(run->count < BK_TREE_RUN_ITEMS_MAX);
    BK_ASSERT(item->sums.of[0] > 0);
    run->items[run->count] = *item;
    run->count += 1;
}

// In a leaf, an item that starts where the last one ends makes it longer.
static void run_add_joining(bk_tree_run *run, const bk_tree_item *item) {
    bk_tree_item *last = run->count > 0 ? &run->items[run->count - 1U] : NULL;
    const bool joins = last != NULL && (uint64_t)last->slot + last->sums.of[0] == item->slot;
    if (!joins) {
        run_add(run, item);
        return;
    }
    BK_ASSERT(last->slot < item->slot);
    BK_ASSERT(item->sums.of[0] > 0);
    last->sums = bk_tree_sums_add(&last->sums, &item->sums);
}

// The items of a node, which is given back.
static void run_add_node(bk_tree_nodes *nodes, bk_tree_run *run, uint32_t index) {
    const bk_tree_node *node = bk_tree_node_at(nodes, index);
    BK_ASSERT(node->count > 0);
    BK_ASSERT(run->count + node->count <= BK_TREE_RUN_ITEMS_MAX);
    for (uint32_t at = 0; at < node->count; at += 1) {
        const bk_tree_item item = bk_tree_node_item(node, at);
        if (at == 0 && node->level == 0) {
            run_add_joining(run, &item);
        } else {
            run_add(run, &item);
        }
    }
    bk_tree_node_empty(nodes, index);
}

static bk_tree_item tree_pack(
    bk_tree_nodes *nodes, uint32_t level, const bk_tree_item *items, uint32_t count) {
    BK_ASSERT(count > 0);
    BK_ASSERT(count <= BK_TREE_NODE_ITEMS_MAX);
    const uint32_t index = bk_tree_node_take(nodes, level);
    bk_tree_node *node = bk_tree_node_at(nodes, index);
    bk_tree_node_count_set(nodes, node, count);
    for (uint32_t at = 0; at < count; at += 1) bk_tree_node_item_set(node, at, &items[at]);
    return (bk_tree_item){.slot = index, .sums = bk_tree_node_total(node)};
}

// What stays at one side of a cut: nothing, the only child, or a node.
static uint32_t tree_side(
    bk_tree_nodes *nodes, uint32_t level, const bk_tree_item *items, uint32_t count) {
    BK_ASSERT(level < BK_TREE_HEIGHT_MAX);
    BK_ASSERT(count <= BK_TREE_NODE_ITEMS_MAX + 1U);
    if (count == 0) return BK_TREE_NONE;
    if (count == 1 && level > 0) return items[0].slot;
    return tree_pack(nodes, level, items, count).slot;
}

// One node, or two halves if they do not fit.
static tree_pair tree_pack_run(bk_tree_nodes *nodes, uint32_t level, const bk_tree_run *run) {
    BK_ASSERT(run->count > 0);
    BK_ASSERT(run->count <= 2U * BK_TREE_NODE_ITEMS_MAX);
    tree_pair pair = {.count = 1};
    if (run->count <= BK_TREE_NODE_ITEMS_MAX) {
        pair.items[0] = tree_pack(nodes, level, run->items, run->count);
        return pair;
    }
    const uint32_t half = run->count / 2U;
    pair.count = 2;
    pair.items[0] = tree_pack(nodes, level, run->items, half);
    pair.items[1] = tree_pack(nodes, level, &run->items[half], run->count - half);
    return pair;
}

// Two neighbours of one level become one or two, and neither is too empty.
static tree_pair tree_balance(bk_tree_nodes *nodes, uint32_t left, uint32_t right) {
    const bk_tree_node *left_node = bk_tree_node_at(nodes, left);
    const bk_tree_node *right_node = bk_tree_node_at(nodes, right);
    const uint32_t level = left_node->level;
    BK_ASSERT(left != right);
    BK_ASSERT(level == right_node->level);
    const uint32_t count = (uint32_t)left_node->count + right_node->count;
    const bool enough = left_node->count >= TREE_ITEMS_MIN && right_node->count >= TREE_ITEMS_MIN;
    if (enough && count > BK_TREE_NODE_ITEMS_MAX) {
        return (tree_pair){
            .count = 2,
            .items = {{.slot = left, .sums = bk_tree_node_total(left_node)},
                {.slot = right, .sums = bk_tree_node_total(right_node)}},
        };
    }
    bk_tree_run run;
    run.count = 0;
    run_add_node(nodes, &run, left);
    run_add_node(nodes, &run, right);
    return tree_pack_run(nodes, level, &run);
}

// Changes one item of a node that is ours for the one or two of `pair`. It leaves in `pair` what
// takes the place of the node. `total` is what the node had, as the one above it says.
static void tree_node_replace(
    bk_tree_nodes *nodes, uint32_t index, uint32_t at, const bk_tree_sums *total, tree_pair *pair) {
    bk_tree_node *node = bk_tree_node_at(nodes, index);
    BK_ASSERT(node->references == 1);
    BK_ASSERT(at < node->count);
    const uint32_t count = node->count;
    if (pair->count == 1) {
        // Without adding up all of its items: every edit goes through here on each level.
        const bk_tree_item old = bk_tree_node_item(node, at);
        const bk_tree_sums others = bk_tree_sums_subtract(total, &old.sums);
        bk_tree_node_item_set(node, at, &pair->items[0]);
        pair->items[0].slot = index;
        pair->items[0].sums = bk_tree_sums_add(&others, &pair->items[0].sums);
        return;
    }
    if (count == BK_TREE_NODE_ITEMS_MAX) {
        bk_tree_run run;
        run.count = 0;
        for (uint32_t from = 0; from < count; from += 1) {
            const bk_tree_item item = bk_tree_node_item(node, from);
            run_add(&run, from == at ? &pair->items[0] : &item);
            if (from == at) run_add(&run, &pair->items[1]);
        }
        const uint32_t level = node->level;
        bk_tree_node_empty(nodes, index);
        *pair = tree_pack_run(nodes, level, &run);
        return;
    }
    bk_tree_node_count_set(nodes, node, count + 1U);
    for (uint32_t to = count; to > at + 1U; to -= 1) {
        const bk_tree_item item = bk_tree_node_item(node, to - 1U);
        bk_tree_node_item_set(node, to, &item);
    }
    bk_tree_node_item_set(node, at + 1U, &pair->items[1]);
    bk_tree_node_item_set(node, at, &pair->items[0]);
    pair->count = 1;
    pair->items[0] = (bk_tree_item){.slot = index, .sums = bk_tree_node_total(node)};
}

// Takes to the root what changed at the end of a path.
static uint32_t tree_path_finish(bk_tree_nodes *nodes, const tree_path *path, tree_pair *pair) {
    BK_ASSERT(path->count <= BK_TREE_HEIGHT_MAX);
    BK_ASSERT(pair->count > 0);
    for (uint32_t step = path->count; step > 1; step -= 1) {
        const bk_tree_node *above = bk_tree_node_at(nodes, path->nodes[step - 2U]);
        const bk_tree_item item = bk_tree_node_item(above, path->at[step - 2U]);
        tree_node_replace(nodes, path->nodes[step - 1U], path->at[step - 1U], &item.sums, pair);
    }
    if (path->count > 0) {
        const bk_tree_sums total = bk_tree_node_total(bk_tree_node_at(nodes, path->nodes[0]));
        tree_node_replace(nodes, path->nodes[0], path->at[0], &total, pair);
    }
    if (pair->count == 1) return pair->items[0].slot;
    const uint32_t level = bk_tree_node_at(nodes, pair->items[0].slot)->level + 1U;
    BK_ASSERT(level < BK_TREE_HEIGHT_MAX);
    return tree_pack(nodes, level, pair->items, pair->count).slot;
}

static void tree_path_add(tree_path *path, uint32_t index, uint32_t at) {
    BK_ASSERT(path->count < BK_TREE_HEIGHT_MAX);
    BK_ASSERT(at < BK_TREE_NODE_ITEMS_MAX);
    path->nodes[path->count] = index;
    path->at[path->count] = at;
    path->count += 1;
}

// One tree after the other. Takes both references.
static uint32_t tree_join(bk_tree_nodes *nodes, uint32_t left, uint32_t right) {
    if (left == BK_TREE_NONE) return right;
    if (right == BK_TREE_NONE) return left;
    const uint32_t left_level = bk_tree_node_at(nodes, left)->level;
    const uint32_t right_level = bk_tree_node_at(nodes, right)->level;
    // The low one hangs from the side of the tall one that is next to it.
    const bool left_is_tall = left_level >= right_level;
    const uint32_t level_low = left_is_tall ? right_level : left_level;
    const uint32_t level_tall = left_is_tall ? left_level : right_level;
    uint32_t tall = bk_tree_node_own(nodes, left_is_tall ? left : right);
    tree_path path = {.count = 0};
    for (uint32_t level = level_tall; level > level_low; level -= 1) {
        bk_tree_node *node = bk_tree_node_at(nodes, tall);
        BK_ASSERT(node->level == level);
        BK_ASSERT(node->count > 0);
        const uint32_t at = left_is_tall ? node->count - 1U : 0U;
        node->slots[at] = bk_tree_node_own(nodes, node->slots[at]);
        tree_path_add(&path, tall, at);
        tall = node->slots[at];
    }
    tree_pair pair = left_is_tall ? tree_balance(nodes, tall, right)
                                  : tree_balance(nodes, left, tall);
    return tree_path_finish(nodes, &path, &pair);
}

// Cuts the leaf where the place is, and gives both sides.
static tree_halves tree_split_leaf(
    bk_tree_nodes *nodes, tree_level *leaf, const bk_tree_sums *inside) {
    bk_tree_item *item = &leaf->run.items[leaf->at];
    const uint32_t rest_count = leaf->run.count - leaf->at;
    BK_ASSERT(rest_count > 0);
    BK_ASSERT(inside->of[0] < item->sums.of[0]);
    if (inside->of[0] == 0) {
        const uint32_t left = tree_side(nodes, 0, leaf->run.items, leaf->at);
        return (tree_halves){.left = left, .right = tree_side(nodes, 0, item, rest_count)};
    }
    const bk_tree_item rest = {
        .slot = item->slot + inside->of[0],
        .sums = bk_tree_sums_subtract(&item->sums, inside),
    };
    item->sums = *inside;
    const uint32_t left = tree_side(nodes, 0, leaf->run.items, leaf->at + 1U);
    *item = rest;
    return (tree_halves){.left = left, .right = tree_side(nodes, 0, item, rest_count)};
}

// Cuts a tree in a place that is inside of it. Takes its reference.
static tree_halves tree_split(bk_tree_nodes *nodes, uint32_t root, const bk_tree_sums *place) {
    const uint32_t height = tree_height(nodes, root);
    BK_ASSERT(height > 0);
    BK_ASSERT(place->of[0] > 0);
    tree_level levels[BK_TREE_HEIGHT_MAX];
    const bk_tree_goal goal = {.sum = 0, .target = place->of[0], .ends_inside = false};
    bk_tree_sums before = {.of = {0}};
    uint32_t index = root;
    for (uint32_t step = height; step > 0; step -= 1) {
        tree_level *level = &levels[step - 1U];
        level->run.count = 0;
        level->at = tree_child(bk_tree_node_at(nodes, index), &goal, &before);
        run_add_node(nodes, &level->run, index);
        index = level->run.items[level->at].slot;
    }
    const bk_tree_sums inside = bk_tree_sums_subtract(place, &before);
    tree_halves halves = tree_split_leaf(nodes, &levels[0], &inside);
    for (uint32_t step = 1; step < height; step += 1) {
        const tree_level *level = &levels[step];
        const uint32_t after = level->at + 1U;
        const uint32_t left = tree_side(nodes, step, level->run.items, level->at);
        const uint32_t right = tree_side(
            nodes, step, &level->run.items[after], level->run.count - after);
        halves.left = tree_join(nodes, left, halves.left);
        halves.right = tree_join(nodes, halves.right, right);
    }
    return halves;
}

// Cuts an item in a place of the whole tree. `item` keeps what is after, and `before` goes there.
static bk_tree_item item_cut(bk_tree_item *item, bk_tree_sums *before, const bk_tree_sums *place) {
    const bk_tree_sums inside = bk_tree_sums_subtract(place, before);
    BK_ASSERT(inside.of[0] > 0);
    BK_ASSERT(inside.of[0] < item->sums.of[0]);
    const bk_tree_item left = {.slot = item->slot, .sums = inside};
    item->slot += inside.of[0];
    item->sums = bk_tree_sums_subtract(&item->sums, &inside);
    *before = *place;
    return left;
}

// Shares out the items of a leaf between what stays, with what enters, and what is removed.
static void leaf_change(const bk_tree_node *leaf, bk_tree_sums before, const bk_tree_change *change,
    bk_tree_run *kept, bk_tree_run *removed) {
    const uint32_t start = change->start.of[0];
    const uint32_t end = change->end.of[0];
    BK_ASSERT(before.of[0] <= start);
    BK_ASSERT(start <= end);
    bool entered = change->item == NULL;
    for (uint32_t at = 0; at < leaf->count; at += 1) {
        bk_tree_item item = bk_tree_node_item(leaf, at);
        const uint32_t item_end = before.of[0] + item.sums.of[0];
        if (before.of[0] < start && item_end > start) {
            const bk_tree_item left = item_cut(&item, &before, &change->start);
            run_add_joining(kept, &left);
        }
        if (before.of[0] >= start && before.of[0] < end && item_end > end) {
            const bk_tree_item left = item_cut(&item, &before, &change->end);
            run_add_joining(removed, &left);
        }
        const bool leaves = before.of[0] >= start && before.of[0] < end;
        if (!entered && before.of[0] >= end) {
            run_add_joining(kept, change->item);
            entered = true;
        }
        run_add_joining(leaves ? removed : kept, &item);
        before = bk_tree_sums_add(&before, &item.sums);
    }
    if (!entered) run_add_joining(kept, change->item);
}

// Makes the nodes of a path of nobody else, and the one below it, whose index it answers. What
// another version of the tree has is copied, so it is only for who is going to write there.
static uint32_t tree_path_own(bk_tree_nodes *nodes, tree_path *path, uint32_t *root) {
    *root = bk_tree_node_own(nodes, *root);
    uint32_t index = *root;
    for (uint32_t step = 0; step < path->count; step += 1) {
        bk_tree_node *node = bk_tree_node_at(nodes, index);
        const uint32_t at = path->at[step];
        BK_ASSERT(at < node->count);
        path->nodes[step] = index;
        node->slots[at] = bk_tree_node_own(nodes, node->slots[at]);
        index = node->slots[at];
    }
    BK_ASSERT(bk_tree_node_at(nodes, index)->level == 0);
    return index;
}

// Most changes stay in one leaf. When this one does not, nothing that can be seen changes.
static bool tree_replace_in_leaf(
    bk_tree_nodes *nodes, uint32_t *root, const bk_tree_change *change, bk_tree_run *removed) {
    BK_ASSERT(*root != BK_TREE_NONE);
    BK_ASSERT(change->tree == BK_TREE_NONE);
    const bool inserts = change->start.of[0] == change->end.of[0];
    const bk_tree_goal goal = {.target = change->start.of[0], .ends_inside = inserts};
    bk_tree_sums before = {.of = {0}};
    tree_path path = {.count = 0};
    uint32_t index = *root;
    for (uint32_t level = bk_tree_node_at(nodes, index)->level; level > 0; level -= 1) {
        const bk_tree_node *node = bk_tree_node_at(nodes, index);
        const uint32_t at = tree_child(node, &goal, &before);
        tree_path_add(&path, index, at);
        index = node->slots[at];
    }
    bk_tree_node *leaf = bk_tree_node_at(nodes, index);
    if (change->end.of[0] - before.of[0] > bk_tree_node_total(leaf).of[0]) return false;

    bk_tree_run kept;
    kept.count = 0;
    leaf_change(leaf, before, change, &kept, removed);
    const uint32_t kept_min = path.count > 0 ? TREE_ITEMS_MIN : 1U;
    if (kept.count < kept_min) return false;

    index = tree_path_own(nodes, &path, root);
    leaf = bk_tree_node_at(nodes, index);
    tree_pair pair = {.count = 1};
    const bool fits = kept.count <= BK_TREE_NODE_ITEMS_MAX;
    const uint32_t count = fits ? kept.count : kept.count / 2U;
    bk_tree_node_count_set(nodes, leaf, count);
    for (uint32_t at = 0; at < count; at += 1) bk_tree_node_item_set(leaf, at, &kept.items[at]);
    pair.items[0] = (bk_tree_item){.slot = index, .sums = bk_tree_node_total(leaf)};
    if (!fits) {
        pair.count = 2;
        pair.items[1] = tree_pack(nodes, 0, &kept.items[count], kept.count - count);
    }
    *root = tree_path_finish(nodes, &path, &pair);
    return true;
}

// Any change: cuts the tree twice, and joins again what stays with what enters.
static uint32_t tree_replace_cutting(
    bk_tree_nodes *nodes, uint32_t *root, const bk_tree_change *change, uint32_t entering) {
    const uint32_t size = bk_tree_total(nodes, *root).of[0];
    const uint32_t start = change->start.of[0];
    const uint32_t end = change->end.of[0];
    BK_ASSERT(start <= end);
    BK_ASSERT(end <= size);
    tree_halves outer = {.left = BK_TREE_NONE, .right = *root};
    if (start == size) outer = (tree_halves){.left = *root, .right = BK_TREE_NONE};
    if (start > 0 && start < size) outer = tree_split(nodes, *root, &change->start);

    tree_halves inner = {.left = BK_TREE_NONE, .right = outer.right};
    if (end > start && end == size) {
        inner = (tree_halves){.left = outer.right, .right = BK_TREE_NONE};
    }
    if (end > start && end < size) {
        const bk_tree_sums place = bk_tree_sums_subtract(&change->end, &change->start);
        inner = tree_split(nodes, outer.right, &place);
    }
    *root = tree_join(nodes, tree_join(nodes, outer.left, entering), inner.right);
    return inner.left;
}

uint32_t bk_tree_replace(
    bk_tree_nodes *nodes, uint32_t *root, const bk_tree_change *change, bk_tree_run *removed) {
    BK_ASSERT(change->start.of[0] <= change->end.of[0]);
    BK_ASSERT(change->item == NULL || change->tree == BK_TREE_NONE);
    removed->count = 0;
    if (*root != BK_TREE_NONE && change->tree == BK_TREE_NONE) {
        if (tree_replace_in_leaf(nodes, root, change, removed)) return BK_TREE_NONE;
        removed->count = 0;
    }
    uint32_t entering = change->tree;
    if (change->item != NULL) entering = tree_pack(nodes, 0, change->item, 1).slot;
    return tree_replace_cutting(nodes, root, change, entering);
}

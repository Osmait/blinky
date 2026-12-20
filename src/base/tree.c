#include "base/tree.h"

#include "base/assert.h"
#include "base/tree_nodes.h"

#include <stdbool.h>
#include <stddef.h>
#include <stdint.h>

// A node with fewer items than this shares with its neighbour, except at the root.
#define TREE_ITEMS_MIN (ED_TREE_NODE_ITEMS_MAX / 3U)

// One or two items that take the place of one, on the way up.
typedef struct tree_pair {
    uint32_t count;
    ed_tree_item items[2];
} tree_pair;

typedef struct tree_path {
    uint32_t count;
    uint32_t nodes[ED_TREE_HEIGHT_MAX];
    uint32_t at[ED_TREE_HEIGHT_MAX];
} tree_path;

typedef struct tree_halves {
    uint32_t left;
    uint32_t right;
} tree_halves;

// The items of a node while its tree is being cut, and which one has the cut inside.
typedef struct tree_level {
    ed_tree_run run;
    uint32_t at;
} tree_level;

ed_tree_sums ed_tree_sums_add(const ed_tree_sums *left, const ed_tree_sums *right) {
    ed_tree_sums added = {.of = {0}};
    for (uint32_t sum = 0; sum < ED_TREE_SUMS; sum += 1) {
        ED_ASSERT(left->of[sum] <= UINT32_MAX - right->of[sum]);
        added.of[sum] = left->of[sum] + right->of[sum];
    }
    return added;
}

ed_tree_sums ed_tree_sums_subtract(const ed_tree_sums *whole, const ed_tree_sums *part) {
    ed_tree_sums rest = {.of = {0}};
    for (uint32_t sum = 0; sum < ED_TREE_SUMS; sum += 1) {
        ED_ASSERT(part->of[sum] <= whole->of[sum]);
        rest.of[sum] = whole->of[sum] - part->of[sum];
    }
    return rest;
}

ed_tree_sums ed_tree_total(const ed_tree_nodes *nodes, uint32_t root) {
    ED_ASSERT(nodes != NULL);
    if (root == ED_TREE_NONE) return (ed_tree_sums){.of = {0}};
    return ed_tree_node_total(ed_tree_node_at(nodes, root));
}

// Which child has the goal inside. Adds to `before` what the ones on its left have.
static uint32_t tree_child(
    const ed_tree_node *node, const ed_tree_goal *goal, ed_tree_sums *before) {
    ED_ASSERT(node->count > 0);
    ED_ASSERT(goal->target < UINT32_MAX);
    const uint32_t *sums = node->sums[goal->sum];
    const uint32_t reach = goal->ends_inside ? goal->target : goal->target + 1U;
    const uint32_t last = node->count - 1U;
    uint32_t position = before->of[goal->sum];
    uint32_t child = 0;
    while (child < last && position + sums[child] < reach) {
        position += sums[child];
        child += 1;
    }
    const ed_tree_sums left = ed_tree_node_before(node, child);
    *before = ed_tree_sums_add(before, &left);
    return child;
}

ed_tree_found ed_tree_find(const ed_tree_nodes *nodes, uint32_t root, const ed_tree_goal *goal) {
    ED_ASSERT(root != ED_TREE_NONE);
    ED_ASSERT(goal->sum < ED_TREE_SUMS);
    ed_tree_found found = {.before = {.of = {0}}};
    const ed_tree_node *node = ed_tree_node_at(nodes, root);
    ED_ASSERT(node->level < ED_TREE_HEIGHT_MAX);
    for (uint32_t level = node->level; level > 0; level -= 1) {
        ED_ASSERT(node->level == level);
        node = ed_tree_node_at(nodes, node->slots[tree_child(node, goal, &found.before)]);
    }
    found.item = ed_tree_node_item(node, tree_child(node, goal, &found.before));
    return found;
}

ed_tree_spot ed_tree_find_spot(
    const ed_tree_nodes *nodes, uint32_t root, uint32_t target, bool ends_inside) {
    ED_ASSERT(root != ED_TREE_NONE);
    ED_ASSERT(target < UINT32_MAX);
    const uint32_t reach = ends_inside ? target : target + 1U;
    const ed_tree_node *node = ed_tree_node_at(nodes, root);
    uint32_t start = 0;
    for (uint32_t step = 0; step < ED_TREE_HEIGHT_MAX; step += 1) {
        const uint32_t last = node->count - 1U;
        ED_ASSERT(last < ED_TREE_NODE_ITEMS_MAX);
        uint32_t at = 0;
        while (at < last && start + node->sums[0][at] < reach) {
            start += node->sums[0][at];
            at += 1;
        }
        if (node->level == 0) {
            return (ed_tree_spot){
                .slot = node->slots[at], .start = start, .size = node->sums[0][at]};
        }
        node = ed_tree_node_at(nodes, node->slots[at]);
    }
    ED_ASSERT(false);
    return (ed_tree_spot){.slot = ED_TREE_NONE};
}

const ed_tree_node *ed_tree_leaf(
    const ed_tree_nodes *nodes, uint32_t root, uint32_t target, ed_tree_sums *before) {
    ED_ASSERT(root != ED_TREE_NONE);
    const ed_tree_goal goal = {.sum = 0, .target = target, .ends_inside = false};
    const ed_tree_node *node = ed_tree_node_at(nodes, root);
    ED_ASSERT(node->level < ED_TREE_HEIGHT_MAX);
    *before = (ed_tree_sums){.of = {0}};
    for (uint32_t level = node->level; level > 0; level -= 1) {
        node = ed_tree_node_at(nodes, node->slots[tree_child(node, &goal, before)]);
    }
    return node;
}

ed_tree_counts ed_tree_count(const ed_tree_nodes *nodes, uint32_t root) {
    const uint32_t size = ed_tree_total(nodes, root).of[0];
    ed_tree_counts counts = {.items = 0, .leaves = 0};
    uint32_t at = 0;
    while (at < size) {
        ed_tree_sums before;
        const ed_tree_node *leaf = ed_tree_leaf(nodes, root, at, &before);
        ED_ASSERT(before.of[0] == at);
        ED_ASSERT(leaf->count > 0);
        counts.items += leaf->count;
        counts.leaves += 1;
        at += ed_tree_node_total(leaf).of[0];
    }
    return counts;
}

static uint32_t tree_height(const ed_tree_nodes *nodes, uint32_t root) {
    if (root == ED_TREE_NONE) return 0;
    const uint32_t height = ed_tree_node_at(nodes, root)->level + 1U;
    ED_ASSERT(height > 0);
    ED_ASSERT(height <= ED_TREE_HEIGHT_MAX);
    return height;
}

uint32_t ed_tree_nodes_needed(const ed_tree_nodes *nodes, uint32_t root, uint32_t added) {
    ED_ASSERT(nodes != NULL);
    const uint32_t height_root = tree_height(nodes, root);
    const uint32_t height_added = tree_height(nodes, added);
    const uint32_t height = height_root > height_added ? height_root : height_added;
    ED_ASSERT(height <= ED_TREE_HEIGHT_MAX);
    return 8U + (6U * (height + 1U));
}

static void run_add(ed_tree_run *run, const ed_tree_item *item) {
    ED_ASSERT(run->count < ED_TREE_RUN_ITEMS_MAX);
    ED_ASSERT(item->sums.of[0] > 0);
    run->items[run->count] = *item;
    run->count += 1;
}

// In a leaf, an item that starts where the last one ends makes it longer.
static void run_add_joining(ed_tree_run *run, const ed_tree_item *item) {
    ed_tree_item *last = run->count > 0 ? &run->items[run->count - 1U] : NULL;
    const bool joins = last != NULL && last->slot + last->sums.of[0] == item->slot;
    if (!joins) {
        run_add(run, item);
        return;
    }
    ED_ASSERT(last->slot < item->slot);
    ED_ASSERT(item->sums.of[0] > 0);
    last->sums = ed_tree_sums_add(&last->sums, &item->sums);
}

// The items of a node, which is given back.
static void run_add_node(ed_tree_nodes *nodes, ed_tree_run *run, uint32_t index) {
    const ed_tree_node *node = ed_tree_node_at(nodes, index);
    ED_ASSERT(node->count > 0);
    ED_ASSERT(run->count + node->count <= ED_TREE_RUN_ITEMS_MAX);
    for (uint32_t at = 0; at < node->count; at += 1) {
        const ed_tree_item item = ed_tree_node_item(node, at);
        if (at == 0 && node->level == 0) {
            run_add_joining(run, &item);
        } else {
            run_add(run, &item);
        }
    }
    ed_tree_node_empty(nodes, index);
}

static ed_tree_item tree_pack(
    ed_tree_nodes *nodes, uint32_t level, const ed_tree_item *items, uint32_t count) {
    ED_ASSERT(count > 0);
    ED_ASSERT(count <= ED_TREE_NODE_ITEMS_MAX);
    const uint32_t index = ed_tree_node_take(nodes, level);
    ed_tree_node *node = ed_tree_node_at(nodes, index);
    node->count = (uint16_t)count;
    for (uint32_t at = 0; at < count; at += 1) ed_tree_node_item_set(node, at, &items[at]);
    return (ed_tree_item){.slot = index, .sums = ed_tree_node_total(node)};
}

// What stays at one side of a cut: nothing, the only child, or a node.
static uint32_t tree_side(
    ed_tree_nodes *nodes, uint32_t level, const ed_tree_item *items, uint32_t count) {
    ED_ASSERT(level < ED_TREE_HEIGHT_MAX);
    ED_ASSERT(count <= ED_TREE_NODE_ITEMS_MAX + 1U);
    if (count == 0) return ED_TREE_NONE;
    if (count == 1 && level > 0) return items[0].slot;
    return tree_pack(nodes, level, items, count).slot;
}

// One node, or two halves if they do not fit.
static tree_pair tree_pack_run(ed_tree_nodes *nodes, uint32_t level, const ed_tree_run *run) {
    ED_ASSERT(run->count > 0);
    ED_ASSERT(run->count <= 2U * ED_TREE_NODE_ITEMS_MAX);
    tree_pair pair = {.count = 1};
    if (run->count <= ED_TREE_NODE_ITEMS_MAX) {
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
static tree_pair tree_balance(ed_tree_nodes *nodes, uint32_t left, uint32_t right) {
    const ed_tree_node *left_node = ed_tree_node_at(nodes, left);
    const ed_tree_node *right_node = ed_tree_node_at(nodes, right);
    const uint32_t level = left_node->level;
    ED_ASSERT(left != right);
    ED_ASSERT(level == right_node->level);
    const uint32_t count = (uint32_t)left_node->count + right_node->count;
    const bool enough = left_node->count >= TREE_ITEMS_MIN && right_node->count >= TREE_ITEMS_MIN;
    if (enough && count > ED_TREE_NODE_ITEMS_MAX) {
        return (tree_pair){
            .count = 2,
            .items = {{.slot = left, .sums = ed_tree_node_total(left_node)},
                {.slot = right, .sums = ed_tree_node_total(right_node)}},
        };
    }
    ed_tree_run run;
    run.count = 0;
    run_add_node(nodes, &run, left);
    run_add_node(nodes, &run, right);
    return tree_pack_run(nodes, level, &run);
}

// Changes one item of a node that is ours for the one or two of `pair`. It leaves in `pair` what
// takes the place of the node.
static void tree_node_replace(ed_tree_nodes *nodes, uint32_t index, uint32_t at, tree_pair *pair) {
    ed_tree_node *node = ed_tree_node_at(nodes, index);
    ED_ASSERT(node->references == 1);
    ED_ASSERT(at < node->count);
    const uint32_t count = node->count;
    if (pair->count == 2 && count == ED_TREE_NODE_ITEMS_MAX) {
        ed_tree_run run;
        run.count = 0;
        for (uint32_t from = 0; from < count; from += 1) {
            const ed_tree_item item = ed_tree_node_item(node, from);
            run_add(&run, from == at ? &pair->items[0] : &item);
            if (from == at) run_add(&run, &pair->items[1]);
        }
        const uint32_t level = node->level;
        ed_tree_node_empty(nodes, index);
        *pair = tree_pack_run(nodes, level, &run);
        return;
    }
    if (pair->count == 2) {
        node->count = (uint16_t)(count + 1U);
        for (uint32_t to = count; to > at + 1U; to -= 1) {
            const ed_tree_item item = ed_tree_node_item(node, to - 1U);
            ed_tree_node_item_set(node, to, &item);
        }
        ed_tree_node_item_set(node, at + 1U, &pair->items[1]);
    }
    ed_tree_node_item_set(node, at, &pair->items[0]);
    pair->count = 1;
    pair->items[0] = (ed_tree_item){.slot = index, .sums = ed_tree_node_total(node)};
}

// Takes to the root what changed at the end of a path.
static uint32_t tree_path_finish(ed_tree_nodes *nodes, const tree_path *path, tree_pair *pair) {
    ED_ASSERT(path->count <= ED_TREE_HEIGHT_MAX);
    ED_ASSERT(pair->count > 0);
    for (uint32_t step = path->count; step > 0; step -= 1) {
        tree_node_replace(nodes, path->nodes[step - 1U], path->at[step - 1U], pair);
    }
    if (pair->count == 1) return pair->items[0].slot;
    const uint32_t level = ed_tree_node_at(nodes, pair->items[0].slot)->level + 1U;
    ED_ASSERT(level < ED_TREE_HEIGHT_MAX);
    return tree_pack(nodes, level, pair->items, pair->count).slot;
}

static void tree_path_add(tree_path *path, uint32_t index, uint32_t at) {
    ED_ASSERT(path->count < ED_TREE_HEIGHT_MAX);
    ED_ASSERT(at < ED_TREE_NODE_ITEMS_MAX);
    path->nodes[path->count] = index;
    path->at[path->count] = at;
    path->count += 1;
}

// One tree after the other. Takes both references.
static uint32_t tree_join(ed_tree_nodes *nodes, uint32_t left, uint32_t right) {
    if (left == ED_TREE_NONE) return right;
    if (right == ED_TREE_NONE) return left;
    const uint32_t left_level = ed_tree_node_at(nodes, left)->level;
    const uint32_t right_level = ed_tree_node_at(nodes, right)->level;
    // The low one hangs from the side of the tall one that is next to it.
    const bool left_is_tall = left_level >= right_level;
    const uint32_t level_low = left_is_tall ? right_level : left_level;
    const uint32_t level_tall = left_is_tall ? left_level : right_level;
    uint32_t tall = ed_tree_node_own(nodes, left_is_tall ? left : right);
    tree_path path = {.count = 0};
    for (uint32_t level = level_tall; level > level_low; level -= 1) {
        ed_tree_node *node = ed_tree_node_at(nodes, tall);
        ED_ASSERT(node->level == level);
        ED_ASSERT(node->count > 0);
        const uint32_t at = left_is_tall ? node->count - 1U : 0U;
        node->slots[at] = ed_tree_node_own(nodes, node->slots[at]);
        tree_path_add(&path, tall, at);
        tall = node->slots[at];
    }
    tree_pair pair = left_is_tall ? tree_balance(nodes, tall, right)
                                  : tree_balance(nodes, left, tall);
    return tree_path_finish(nodes, &path, &pair);
}

// Cuts the leaf where the place is, and gives both sides.
static tree_halves tree_split_leaf(
    ed_tree_nodes *nodes, tree_level *leaf, const ed_tree_sums *inside) {
    ed_tree_item *item = &leaf->run.items[leaf->at];
    const uint32_t rest_count = leaf->run.count - leaf->at;
    ED_ASSERT(rest_count > 0);
    ED_ASSERT(inside->of[0] < item->sums.of[0]);
    if (inside->of[0] == 0) {
        const uint32_t left = tree_side(nodes, 0, leaf->run.items, leaf->at);
        return (tree_halves){.left = left, .right = tree_side(nodes, 0, item, rest_count)};
    }
    const ed_tree_item rest = {
        .slot = item->slot + inside->of[0],
        .sums = ed_tree_sums_subtract(&item->sums, inside),
    };
    item->sums = *inside;
    const uint32_t left = tree_side(nodes, 0, leaf->run.items, leaf->at + 1U);
    *item = rest;
    return (tree_halves){.left = left, .right = tree_side(nodes, 0, item, rest_count)};
}

// Cuts a tree in a place that is inside of it. Takes its reference.
static tree_halves tree_split(ed_tree_nodes *nodes, uint32_t root, const ed_tree_sums *place) {
    const uint32_t height = tree_height(nodes, root);
    ED_ASSERT(height > 0);
    ED_ASSERT(place->of[0] > 0);
    tree_level levels[ED_TREE_HEIGHT_MAX];
    const ed_tree_goal goal = {.sum = 0, .target = place->of[0], .ends_inside = false};
    ed_tree_sums before = {.of = {0}};
    uint32_t index = root;
    for (uint32_t step = height; step > 0; step -= 1) {
        tree_level *level = &levels[step - 1U];
        level->run.count = 0;
        level->at = tree_child(ed_tree_node_at(nodes, index), &goal, &before);
        run_add_node(nodes, &level->run, index);
        index = level->run.items[level->at].slot;
    }
    const ed_tree_sums inside = ed_tree_sums_subtract(place, &before);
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
static ed_tree_item item_cut(ed_tree_item *item, ed_tree_sums *before, const ed_tree_sums *place) {
    const ed_tree_sums inside = ed_tree_sums_subtract(place, before);
    ED_ASSERT(inside.of[0] > 0);
    ED_ASSERT(inside.of[0] < item->sums.of[0]);
    const ed_tree_item left = {.slot = item->slot, .sums = inside};
    item->slot += inside.of[0];
    item->sums = ed_tree_sums_subtract(&item->sums, &inside);
    *before = *place;
    return left;
}

// Shares out the items of a leaf between what stays, with what enters, and what is removed.
static void leaf_change(const ed_tree_node *leaf, ed_tree_sums before, const ed_tree_change *change,
    ed_tree_run *kept, ed_tree_run *removed) {
    const uint32_t start = change->start.of[0];
    const uint32_t end = change->end.of[0];
    ED_ASSERT(before.of[0] <= start);
    ED_ASSERT(start <= end);
    bool entered = change->item == NULL;
    for (uint32_t at = 0; at < leaf->count; at += 1) {
        ed_tree_item item = ed_tree_node_item(leaf, at);
        const uint32_t item_end = before.of[0] + item.sums.of[0];
        if (before.of[0] < start && item_end > start) {
            const ed_tree_item left = item_cut(&item, &before, &change->start);
            run_add_joining(kept, &left);
        }
        if (before.of[0] >= start && before.of[0] < end && item_end > end) {
            const ed_tree_item left = item_cut(&item, &before, &change->end);
            run_add_joining(removed, &left);
        }
        const bool leaves = before.of[0] >= start && before.of[0] < end;
        if (!entered && before.of[0] >= end) {
            run_add_joining(kept, change->item);
            entered = true;
        }
        run_add_joining(leaves ? removed : kept, &item);
        before = ed_tree_sums_add(&before, &item.sums);
    }
    if (!entered) run_add_joining(kept, change->item);
}

// Most changes stay in one leaf. When this one does not, nothing that can be seen changes.
static bool tree_replace_in_leaf(
    ed_tree_nodes *nodes, uint32_t *root, const ed_tree_change *change, ed_tree_run *removed) {
    ED_ASSERT(*root != ED_TREE_NONE);
    ED_ASSERT(change->tree == ED_TREE_NONE);
    const bool inserts = change->start.of[0] == change->end.of[0];
    const ed_tree_goal goal = {.target = change->start.of[0], .ends_inside = inserts};
    ed_tree_sums before = {.of = {0}};
    tree_path path = {.count = 0};
    *root = ed_tree_node_own(nodes, *root);
    uint32_t index = *root;
    for (uint32_t level = ed_tree_node_at(nodes, index)->level; level > 0; level -= 1) {
        ed_tree_node *node = ed_tree_node_at(nodes, index);
        const uint32_t at = tree_child(node, &goal, &before);
        node->slots[at] = ed_tree_node_own(nodes, node->slots[at]);
        tree_path_add(&path, index, at);
        index = node->slots[at];
    }
    ed_tree_node *leaf = ed_tree_node_at(nodes, index);
    if (change->end.of[0] - before.of[0] > ed_tree_node_total(leaf).of[0]) return false;

    ed_tree_run kept;
    kept.count = 0;
    leaf_change(leaf, before, change, &kept, removed);
    const uint32_t kept_min = path.count > 0 ? TREE_ITEMS_MIN : 1U;
    if (kept.count < kept_min) return false;

    tree_pair pair = {.count = 1};
    const bool fits = kept.count <= ED_TREE_NODE_ITEMS_MAX;
    const uint32_t count = fits ? kept.count : kept.count / 2U;
    leaf->count = (uint16_t)count;
    for (uint32_t at = 0; at < count; at += 1) ed_tree_node_item_set(leaf, at, &kept.items[at]);
    pair.items[0] = (ed_tree_item){.slot = index, .sums = ed_tree_node_total(leaf)};
    if (!fits) {
        pair.count = 2;
        pair.items[1] = tree_pack(nodes, 0, &kept.items[count], kept.count - count);
    }
    *root = tree_path_finish(nodes, &path, &pair);
    return true;
}

// Any change: cuts the tree twice, and joins again what stays with what enters.
static uint32_t tree_replace_cutting(
    ed_tree_nodes *nodes, uint32_t *root, const ed_tree_change *change, uint32_t entering) {
    const uint32_t size = ed_tree_total(nodes, *root).of[0];
    const uint32_t start = change->start.of[0];
    const uint32_t end = change->end.of[0];
    ED_ASSERT(start <= end);
    ED_ASSERT(end <= size);
    tree_halves outer = {.left = ED_TREE_NONE, .right = *root};
    if (start == size) outer = (tree_halves){.left = *root, .right = ED_TREE_NONE};
    if (start > 0 && start < size) outer = tree_split(nodes, *root, &change->start);

    tree_halves inner = {.left = ED_TREE_NONE, .right = outer.right};
    if (end > start && end == size) {
        inner = (tree_halves){.left = outer.right, .right = ED_TREE_NONE};
    }
    if (end > start && end < size) {
        const ed_tree_sums place = ed_tree_sums_subtract(&change->end, &change->start);
        inner = tree_split(nodes, outer.right, &place);
    }
    *root = tree_join(nodes, tree_join(nodes, outer.left, entering), inner.right);
    return inner.left;
}

uint32_t ed_tree_replace(
    ed_tree_nodes *nodes, uint32_t *root, const ed_tree_change *change, ed_tree_run *removed) {
    ED_ASSERT(change->start.of[0] <= change->end.of[0]);
    ED_ASSERT(change->item == NULL || change->tree == ED_TREE_NONE);
    removed->count = 0;
    if (*root != ED_TREE_NONE && change->tree == ED_TREE_NONE) {
        if (tree_replace_in_leaf(nodes, root, change, removed)) return ED_TREE_NONE;
        removed->count = 0;
    }
    uint32_t entering = change->tree;
    if (change->item != NULL) entering = tree_pack(nodes, 0, change->item, 1).slot;
    return tree_replace_cutting(nodes, root, change, entering);
}

static void tree_check_node(const ed_tree_node *node, bool is_root) {
    ED_ASSERT(node->references > 0);
    ED_ASSERT(node->level < ED_TREE_HEIGHT_MAX);
    ED_ASSERT(node->count <= ED_TREE_NODE_ITEMS_MAX);
    const uint32_t count_min = node->level > 0 ? 2U : 1U;
    ED_ASSERT(node->count >= (is_root ? count_min : TREE_ITEMS_MIN));
    for (uint32_t at = 0; at < node->count; at += 1) {
        const ed_tree_item item = ed_tree_node_item(node, at);
        ED_ASSERT(item.sums.of[0] > 0);
        if (node->level > 0 || at == 0) continue;
        const ed_tree_item before = ed_tree_node_item(node, at - 1U);
        ED_ASSERT(before.slot + before.sums.of[0] != item.slot);
    }
}

void ed_tree_check(const ed_tree_nodes *nodes, uint32_t root) {
    if (root == ED_TREE_NONE) return;
    tree_check_node(ed_tree_node_at(nodes, root), true);
    tree_path path = {.count = 0};
    tree_path_add(&path, root, 0);
    // Each turn goes down to one child or up once, so it ends after twice the nodes of the tree.
    while (path.count > 0) {
        const ed_tree_node *node = ed_tree_node_at(nodes, path.nodes[path.count - 1U]);
        uint32_t *at = &path.at[path.count - 1U];
        if (node->level == 0 || *at == node->count) {
            path.count -= 1;
            continue;
        }
        const ed_tree_item item = ed_tree_node_item(node, *at);
        *at += 1;
        const ed_tree_node *child = ed_tree_node_at(nodes, item.slot);
        ED_ASSERT(child->level + 1U == node->level);
        tree_check_node(child, false);
        const ed_tree_sums total = ed_tree_node_total(child);
        for (uint32_t sum = 0; sum < ED_TREE_SUMS; sum += 1) {
            ED_ASSERT(total.of[sum] == item.sums.of[sum]);
        }
        tree_path_add(&path, item.slot, 0);
    }
}

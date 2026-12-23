#include "language/bracket_walk.h"

#include "base/assert.h"
#include "edit/brackets.h"
#include "language/bracket_rest.h"
#include "language/bracket_state.h"
#include "language/bracket_tree.h"
#include "rules/bracket_kinds.h"
#include "rules/grammar.h"

#include <stdbool.h>
#include <stddef.h>
#include <stdint.h>

#define WALK_NODE_NONE UINT32_MAX
#define WALK_STEPS_NEAR 200U // Two leaves. With more, the next question starts from this one.

static void walk_misses_forget(bk_bracket_walk *walk) {
    for (uint32_t index = 0; index < BK_BRACKET_MISSES; index += 1) {
        walk->misses[index] = (bk_bracket_miss){.kind = BK_BRACKET_NONE};
    }
    walk->misses_next = 0;
}

// Only the first `kept` open ones stay.
static void walk_cut(bk_bracket_walk *walk, uint32_t kept) {
    BK_ASSERT(kept <= walk->depth);
    BK_ASSERT(walk->depth <= BK_BRACKETS_DEPTH_MAX);
    walk->depth = kept;
    for (uint32_t index = 0; index < BK_BRACKET_MISSES; index += 1) {
        if (walk->misses[index].clear > kept) walk->misses[index].clear = kept;
    }
}

bk_bracket_walk bk_bracket_walk_start(bk_bracket_tree *tree) {
    BK_ASSERT(tree->levels > 0);
    bk_bracket_rest_settle(tree);
    BK_ASSERT(tree->nodes[tree->root].is_rest_known);
    bk_bracket_walk walk;
    walk.tree = tree;
    walk.depth = 0;
    walk_misses_forget(&walk);
    walk.steps = 0;
    walk.path = bk_bracket_tree_seek(tree, 1U);
    walk.is_end = bk_bracket_path_is_end(tree, &walk.path);
    return walk;
}

// From where the last question was, or from the start if some bracket before it changed.
static bk_bracket_walk walk_resume(bk_bracket_tree *tree) {
    const bk_bracket_near *near = &tree->near;
    BK_ASSERT(near->key > 0);
    BK_ASSERT(near->depth <= BK_BRACKETS_DEPTH_MAX);
    const bk_bracket_path path = bk_bracket_tree_seek(tree, near->key);
    // Without room, the last items of the tree go.
    if (path.before != near->before) return bk_bracket_walk_start(tree);
    bk_bracket_rest_settle(tree);
    bk_bracket_walk walk;
    walk.tree = tree;
    walk.depth = near->depth;
    walk_misses_forget(&walk);
    walk.steps = 0;
    walk.path = path;
    walk.is_end = bk_bracket_path_is_end(tree, &path);
    for (uint32_t index = 0; index < near->depth; index += 1) {
        walk.opens[index] = (bk_bracket_left){
            .node = WALK_NODE_NONE, .before = near->keys[index], .kind = near->kinds[index]};
    }
    return walk;
}

static void walk_keep(const bk_bracket_walk *walk, uint32_t key) {
    bk_bracket_near *near = &walk->tree->near;
    BK_ASSERT(key > walk->path.before);
    BK_ASSERT(walk->depth <= BK_BRACKETS_DEPTH_MAX);
    near->key = key;
    near->before = walk->path.before;
    near->depth = walk->depth;
    for (uint32_t index = 0; index < walk->depth; index += 1) {
        near->keys[index] = bk_bracket_left_key(walk, index);
        near->kinds[index] = walk->opens[index].kind;
    }
}

bk_bracket_walk bk_bracket_walk_start_near(bk_bracket_tree *tree, uint32_t key) {
    BK_ASSERT(key > 0);
    BK_ASSERT(tree->levels > 0);
    const bool is_after = tree->near.key > 0 && tree->near.key <= key;
    bk_bracket_walk walk = is_after ? walk_resume(tree) : bk_bracket_walk_start(tree);
    (void)bk_bracket_walk_to(&walk, &(bk_bracket_goal){.key = key});
    // A screen asks for its start and for the cursor: the first one has to stay.
    if (!is_after || walk.steps > WALK_STEPS_NEAR) walk_keep(&walk, key);
    return walk;
}

uint32_t bk_bracket_left_key(const bk_bracket_walk *walk, uint32_t index) {
    BK_ASSERT(index < walk->depth);
    const bk_bracket_left *open = &walk->opens[index];
    BK_ASSERT(open->kind != BK_BRACKET_NONE);
    if (open->node == WALK_NODE_NONE) return open->before;
    return bk_bracket_rest_key(walk->tree, *open);
}

// The nearest open bracket below `depth` that a closing one closes, or `BK_INDEX_NONE`.
static uint32_t walk_closed(bk_bracket_walk *walk, uint32_t depth, const bk_bracket_kind *close) {
    BK_ASSERT(depth <= walk->depth);
    BK_ASSERT(close->is_close);
    const bk_bracket_kind *kinds = walk->tree->languages->bracket_kinds.kinds;
    const uint32_t kind = (uint32_t)(close - kinds);
    bk_bracket_miss *miss = NULL;
    for (uint32_t index = 0; index < BK_BRACKET_MISSES; index += 1) {
        if (walk->misses[index].kind == kind) miss = &walk->misses[index];
    }
    const uint32_t clear = miss == NULL ? 0 : miss->clear;
    BK_ASSERT(clear <= walk->depth);
    for (uint32_t index = depth; index > clear; index -= 1) {
        if (bk_bracket_closes(close, &kinds[walk->opens[index - 1U].kind])) return index - 1U;
    }
    if (miss == NULL) {
        miss = &walk->misses[walk->misses_next];
        walk->misses_next = (walk->misses_next + 1U) % BK_BRACKET_MISSES;
        *miss = (bk_bracket_miss){.kind = kind};
    }
    if (depth > miss->clear) miss->clear = depth;
    return BK_INDEX_NONE;
}

bk_bracket_step bk_bracket_walk_step(bk_bracket_walk *walk) {
    BK_ASSERT(!walk->is_end);
    const bk_bracket_tree *tree = walk->tree;
    BK_ASSERT(tree->levels > 0);
    BK_ASSERT(tree->levels <= BK_BRACKET_LEVELS_MAX);
    const uint32_t item =
        bk_bracket_path_leaf(tree, &walk->path)->of.leaf.items[walk->path.at[tree->levels - 1U]];
    bk_bracket_step step = {.role = BK_BRACKET_TEXT,
        .key = walk->path.before + bk_bracket_item_gap(item),
        .kind = bk_bracket_item_kind(item),
        .closed = BK_INDEX_NONE};
    BK_ASSERT(step.key > walk->path.before);
    if (step.kind == BK_BRACKET_NONE) return step;
    const bk_bracket_kind *kind = bk_bracket_kind_at(tree->languages, step.kind);
    if (!kind->is_close) {
        if (walk->depth < BK_BRACKETS_DEPTH_MAX) step.role = BK_BRACKET_OPENS;
        return step;
    }
    step.closed = walk_closed(walk, walk->depth, kind);
    step.role = step.closed == BK_INDEX_NONE ? BK_BRACKET_UNEXPECTED : BK_BRACKET_CLOSES;
    return step;
}

void bk_bracket_walk_over(bk_bracket_walk *walk, const bk_bracket_step *step) {
    BK_ASSERT(!walk->is_end);
    BK_ASSERT(step->key > walk->path.before);
    if (step->role == BK_BRACKET_CLOSES) walk_cut(walk, step->closed);
    if (step->role == BK_BRACKET_OPENS) {
        walk->opens[walk->depth] = (bk_bracket_left){
            .node = WALK_NODE_NONE, .before = step->key, .kind = (uint16_t)step->kind};
        walk->depth += 1;
    }
    bk_bracket_path_next(walk->tree, &walk->path);
    walk->is_end = bk_bracket_path_is_end(walk->tree, &walk->path);
}

static bool walk_stops(
    const bk_bracket_walk *walk, const bk_bracket_goal *goal, const bk_bracket_step *step) {
    BK_ASSERT(step->key > 0);
    if (step->key >= goal->key) return true;
    if (step->role == BK_BRACKET_CLOSES && step->closed < goal->floor) return true;
    if (step->role == BK_BRACKET_UNEXPECTED && goal->unexpected != NULL) {
        const bk_bracket_kind *close = bk_bracket_kind_at(walk->tree->languages, step->kind);
        BK_ASSERT(close->is_close);
        if (bk_bracket_closes(close, goal->unexpected)) return true;
    }
    return goal->is_paired && (step->role == BK_BRACKET_OPENS || step->role == BK_BRACKET_CLOSES);
}

// The rest of a node over the stack, which stays as it is until nothing in it stops the walk.
typedef struct walk_try {
    uint32_t kept; // Of the stack.
    uint32_t count;
    bk_bracket_left fresh[BK_BRACKETS_DEPTH_MAX]; // Over those.
} walk_try;

// A run of closing brackets. False if one of them is what the walk looks for.
static bool walk_try_close(
    bk_bracket_walk *walk, const bk_bracket_goal *goal, bk_bracket_run run, walk_try *made) {
    const bk_bracket_kind *kinds = walk->tree->languages->bracket_kinds.kinds;
    const bk_bracket_kind *close = &kinds[run.kind];
    BK_ASSERT(close->is_close);
    BK_ASSERT(run.count > 0);
    for (uint32_t left = run.count; left > 0; left -= 1) {
        uint32_t index = made->count;
        while (index > 0 && !bk_bracket_closes(close, &kinds[made->fresh[index - 1U].kind])) {
            index -= 1;
        }
        if (index > 0) {
            made->count = index - 1U;
            continue;
        }
        const uint32_t closed = walk_closed(walk, made->kept, close);
        if (closed == BK_INDEX_NONE) {
            return goal->unexpected == NULL || !bk_bracket_closes(close, goal->unexpected);
        }
        if (closed < goal->floor || goal->is_paired) return false;
        made->kept = closed;
        made->count = 0;
    }
    return true;
}

// Plays the rest of a child of the last branch of a way instead of its brackets. False if what the
// walk looks for is inside: then nothing changed.
static bool walk_play(
    bk_bracket_walk *walk, const bk_bracket_goal *goal, uint32_t index, uint32_t level) {
    const bk_bracket_node *node = &walk->tree->nodes[index];
    BK_ASSERT(node->is_rest_known);
    BK_ASSERT(level < walk->tree->levels);
    walk->steps += 1;
    BK_ASSERT(walk->depth + node->height <= BK_BRACKETS_DEPTH_MAX);
    if (goal->is_paired && node->height > 0) return false;
    walk_try made;
    made.kept = walk->depth;
    made.count = 0;
    const bool is_leaf = level + 1U == walk->tree->levels;
    for (uint32_t entry = 0; entry < bk_bracket_rest_count(node); entry += 1) {
        const bk_bracket_run run = bk_bracket_rest_at(node, is_leaf, entry);
        if (bk_bracket_kind_at(walk->tree->languages, run.kind)->is_close) {
            if (!walk_try_close(walk, goal, run, &made)) return false;
            continue;
        }
        BK_ASSERT(made.kept + made.count + run.count <= BK_BRACKETS_DEPTH_MAX);
        for (uint32_t nth = 0; nth < run.count; nth += 1) {
            made.fresh[made.count] = (bk_bracket_left){.node = index,
                .before = walk->path.before,
                .kind = run.kind,
                .level = (uint8_t)level,
                .entry = (uint8_t)entry,
                .nth = (uint8_t)nth};
            made.count += 1;
        }
    }
    walk_cut(walk, made.kept);
    for (uint32_t open = 0; open < made.count; open += 1) {
        walk->opens[made.kept + open] = made.fresh[open];
    }
    walk->depth = made.kept + made.count;
    return true;
}

// The same for a branch whose rest cannot be played: with what it does to the brackets that are
// open now. False if it is not known either.
static bool walk_state(
    bk_bracket_walk *walk, const bk_bracket_goal *goal, uint32_t index, uint32_t level) {
    BK_ASSERT(level < walk->tree->levels);
    BK_ASSERT(goal->floor <= walk->depth);
    if (level + 1U == walk->tree->levels) return false;
    const bk_bracket_state *state = bk_bracket_state_of(
        walk->tree, (bk_bracket_child){.node = index, .level = level}, walk->opens, walk->depth);
    walk->steps += 1;
    if (state == NULL) return false;
    const uint32_t kept = walk->depth - state->looked;
    if (kept < goal->floor) return false;
    if (goal->is_paired && (state->looked > 0 || state->height > 0)) return false;
    const bk_bracket_kind *kinds = walk->tree->languages->bracket_kinds.kinds;
    for (uint32_t unmet = 0; unmet < state->unmet_count && goal->unexpected != NULL; unmet += 1) {
        if (bk_bracket_closes(&kinds[state->unmet[unmet]], goal->unexpected)) return false;
    }
    walk_cut(walk, kept);
    for (uint32_t open = 0; open < state->left; open += 1) {
        walk->opens[kept + open] = (bk_bracket_left){.node = WALK_NODE_NONE,
            .before = walk->path.before + state->left_keys[open],
            .kind = state->left_kinds[open]};
    }
    walk->depth = kept + state->left;
    return true;
}

// Goes from the first item of a node to the first one after it, once its rest is played.
static void walk_skip(bk_bracket_walk *walk, uint32_t level, uint32_t size) {
    const bk_bracket_tree *tree = walk->tree;
    bk_bracket_path *path = &walk->path;
    BK_ASSERT(level > 0);
    BK_ASSERT(size > 0);
    path->before += size;
    walk->is_end = path->before == tree->size;
    while (level > 0 && path->at[level - 1U] + 1U == tree->nodes[path->nodes[level - 1U]].count) {
        level -= 1;
    }
    BK_ASSERT(walk->is_end == (level == 0));
    if (level == 0) return;
    path->at[level - 1U] += 1;
    for (; level < tree->levels; level += 1) {
        const bk_bracket_node *above = &tree->nodes[path->nodes[level - 1U]];
        path->nodes[level] = above->of.branch.children[path->at[level - 1U]];
        path->at[level] = 0;
    }
}

// Plays the greatest node that starts at the next item and that the goal lets it play.
static bool walk_node(bk_bracket_walk *walk, const bk_bracket_goal *goal) {
    const bk_bracket_tree *tree = walk->tree;
    const bk_bracket_path *path = &walk->path;
    BK_ASSERT(!walk->is_end);
    uint32_t level = tree->levels; // The one of the greatest node that starts here.
    while (level > 0 && path->at[level - 1U] == 0) level -= 1;
    if (level == 0) level = 1; // The root is not worth it.
    for (; level < tree->levels; level += 1) {
        const bk_bracket_branch *above = &tree->nodes[path->nodes[level - 1U]].of.branch;
        const uint32_t size = above->sizes[path->at[level - 1U]];
        if (size >= goal->key - path->before) continue; // Its last item is the goal or after it.
        const uint32_t height = tree->nodes[path->nodes[level]].height;
        const bool has_rest = walk->depth + height <= BK_BRACKETS_DEPTH_MAX;
        const bool is_over = has_rest ? walk_play(walk, goal, path->nodes[level], level)
                                      : walk_state(walk, goal, path->nodes[level], level);
        if (!is_over) continue;
        walk_skip(walk, level, size);
        return true;
    }
    return false;
}

bool bk_bracket_walk_to(bk_bracket_walk *walk, const bk_bracket_goal *goal) {
    BK_ASSERT(goal->key > 0);
    BK_ASSERT(goal->floor <= walk->depth);
    while (!walk->is_end) {
        if (goal->key <= walk->path.before) return true;
        if (walk_node(walk, goal)) continue;
        walk->steps += 1;
        const bk_bracket_step step = bk_bracket_walk_step(walk);
        if (walk_stops(walk, goal, &step)) return true;
        bk_bracket_walk_over(walk, &step);
    }
    return false;
}

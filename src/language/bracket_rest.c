#include "language/bracket_rest.h"

#include "base/assert.h"
#include "edit/brackets.h"
#include "language/bracket_tree.h"
#include "rules/bracket_kinds.h"

#include <stdbool.h>
#include <stddef.h>
#include <stdint.h>

uint32_t bk_bracket_rest_count(const bk_bracket_node *node) {
    BK_ASSERT(node->is_rest_known);
    BK_ASSERT(node->rest_count != BK_BRACKET_REST_NONE);
    return node->rest_count;
}

bk_bracket_run bk_bracket_rest_at(const bk_bracket_node *node, bool is_leaf, uint32_t entry) {
    BK_ASSERT(node->is_rest_known);
    BK_ASSERT(entry < node->rest_count);
    if (!is_leaf) return node->of.branch.rest[entry];
    const uint32_t item = node->of.leaf.items[node->of.leaf.rest[entry]];
    return (bk_bracket_run){.kind = (uint16_t)bk_bracket_item_kind(item), .count = 1};
}

// A rest while it is made.
typedef struct rest_draft {
    const bk_bracket_tree *tree;
    uint32_t count;
    uint32_t open;   // The open brackets in it: at most so many are left from what was read.
    uint32_t height; // At most so many were open at once.
} rest_draft;

// A closing bracket goes to the nearest open one that it closes. False if a closing bracket that
// is still there is before it, or there is none.
static bool rest_close(rest_draft *draft, const bk_bracket_kind *close) {
    BK_ASSERT(close->is_close);
    BK_ASSERT(draft->tree->draft != NULL);
    bk_bracket_draft *runs = draft->tree->draft;
    uint32_t above = 0;
    for (uint32_t index = draft->count; index > 0; index -= 1) {
        bk_bracket_draft *run = &runs[index - 1U];
        const bk_bracket_kind *open = bk_bracket_kind_at(draft->tree->languages, run->kind);
        if (open->is_close) return false;
        if (!bk_bracket_closes(close, open)) {
            above += run->count;
            continue;
        }
        run->count -= 1;
        draft->count = run->count == 0 ? index - 1U : index;
        draft->open -= above + 1U;
        return true;
    }
    return false;
}

static void rest_add(rest_draft *draft, bk_bracket_draft run) {
    const bk_bracket_kind *kind = bk_bracket_kind_at(draft->tree->languages, run.kind);
    BK_ASSERT(run.count > 0);
    BK_ASSERT(draft->count < BK_BRACKET_BRANCH_MAX * BK_BRACKET_LEAF_MAX);
    if (!kind->is_close) {
        draft->open += run.count;
    } else {
        while (run.count > 0 && rest_close(draft, kind)) run.count -= 1;
        if (run.count == 0) return;
    }
    draft->tree->draft[draft->count] = run;
    draft->count += 1;
}

// The brackets of a leaf, one by one.
static void rest_make_leaf(rest_draft *draft, const bk_bracket_node *node) {
    BK_ASSERT(draft->count == 0);
    BK_ASSERT(draft->open == 0);
    for (uint32_t item = 0; item < node->count; item += 1) {
        const uint32_t kind = bk_bracket_item_kind(node->of.leaf.items[item]);
        if (kind == BK_BRACKET_NONE) continue;
        const bk_bracket_draft run = {
            .kind = (uint16_t)kind, .count = 1, .child = (uint8_t)item, .entry = 0};
        rest_add(draft, run);
        if (draft->open > draft->height) draft->height = draft->open;
    }
}

// The rests of its children, one after another. False if one of them has none.
static bool rest_make_branch(rest_draft *draft, const bk_bracket_node *node, uint32_t level) {
    BK_ASSERT(draft->count == 0);
    BK_ASSERT(level + 1U < draft->tree->levels);
    const bool is_leaf = level + 2U == draft->tree->levels;
    for (uint32_t child = 0; child < node->count; child += 1) {
        const bk_bracket_node *below = &draft->tree->nodes[node->of.branch.children[child]];
        BK_ASSERT(below->is_rest_known);
        if (below->rest_count == BK_BRACKET_REST_NONE) return false;
        const uint32_t height = draft->open + below->height;
        if (height > draft->height) draft->height = height;
        for (uint32_t entry = 0; entry < below->rest_count; entry += 1) {
            const bk_bracket_run run = bk_bracket_rest_at(below, is_leaf, entry);
            rest_add(draft, (bk_bracket_draft){.kind = run.kind,
                                .count = run.count,
                                .child = (uint8_t)child,
                                .entry = (uint8_t)entry});
        }
        if (draft->height > BK_BRACKETS_DEPTH_MAX) return false;
    }
    return true;
}

// Writes the runs of a branch. False if they do not fit.
static bool rest_write(const rest_draft *draft, bk_bracket_node *node) {
    BK_ASSERT(draft->count <= BK_BRACKET_BRANCH_MAX * BK_BRACKET_LEAF_MAX);
    uint32_t count = 0;
    for (uint32_t index = 0; index < draft->count; index += 1) {
        const bk_bracket_draft *run = &draft->tree->draft[index];
        BK_ASSERT(run->count > 0);
        bk_bracket_run *last = count > 0 ? &node->of.branch.rest[count - 1U] : NULL;
        if (last != NULL && last->kind == run->kind) {
            if (run->count > UINT16_MAX - last->count) return false;
            last->count = (uint16_t)(last->count + run->count);
            continue;
        }
        if (count == BK_BRACKET_RUNS_MAX) return false;
        node->of.branch.rest[count] = (bk_bracket_run){.kind = run->kind, .count = run->count};
        count += 1;
    }
    node->rest_count = (uint8_t)count;
    return true;
}

// The children of the node have theirs.
static void rest_of(bk_bracket_tree *tree, uint32_t index, uint32_t level) {
    bk_bracket_node *node = &tree->nodes[index];
    BK_ASSERT(!node->is_rest_known);
    // Its brackets changed, so what it did with the ones before it is not true any more.
    if (node->state > 0) {
        tree->states[node->state - 1U].is_known = false;
        tree->states[node->state - 1U].is_lost = false;
    }
    rest_draft draft = {.tree = tree};
    bool has_rest = true;
    if (level + 1U == tree->levels) {
        rest_make_leaf(&draft, node);
        BK_ASSERT(draft.count <= node->count);
        node->rest_count = (uint8_t)draft.count;
        for (uint32_t entry = 0; entry < draft.count; entry += 1) {
            node->of.leaf.rest[entry] = tree->draft[entry].child;
        }
    } else {
        has_rest = rest_make_branch(&draft, node, level) && rest_write(&draft, node);
    }
    node->height = draft.height > UINT8_MAX ? UINT8_MAX : (uint8_t)draft.height;
    // A node that nobody can play says so in its height too.
    if (!has_rest) {
        node->rest_count = BK_BRACKET_REST_NONE;
        node->height = UINT8_MAX;
    }
    node->is_rest_known = true;
}

void bk_bracket_rest_settle(bk_bracket_tree *tree) {
    BK_ASSERT(tree->levels > 0);
    BK_ASSERT(tree->levels <= BK_BRACKET_LEVELS_MAX);
    uint32_t nodes[BK_BRACKET_LEVELS_MAX] = {tree->root};
    uint32_t next[BK_BRACKET_LEVELS_MAX] = {0};
    uint32_t level = 0;
    while (!tree->nodes[tree->root].is_rest_known) {
        const bk_bracket_node *node = &tree->nodes[nodes[level]];
        uint32_t child = level + 1U == tree->levels ? node->count : next[level];
        while (child < node->count && tree->nodes[node->of.branch.children[child]].is_rest_known) {
            child += 1;
        }
        if (child < node->count) {
            next[level] = child + 1U;
            level += 1;
            nodes[level] = node->of.branch.children[child];
            next[level] = 0;
            continue;
        }
        rest_of(tree, nodes[level], level);
        if (level > 0) level -= 1;
    }
}

// Goes from an open bracket of the rest of a branch to the one of the child that has it.
static void rest_down(const bk_bracket_tree *tree, bk_bracket_left *open) {
    const bk_bracket_node *node = &tree->nodes[open->node];
    BK_ASSERT(node->is_rest_known);
    rest_draft draft = {.tree = tree};
    const bool has_rest = rest_make_branch(&draft, node, open->level);
    BK_ASSERT(has_rest);
    bool is_found = false;
    uint32_t entry = 0;
    uint32_t nth = open->nth;
    for (uint32_t index = 0; index < draft.count && !is_found; index += 1) {
        const bk_bracket_draft *run = &tree->draft[index];
        if (index > 0 && run->kind != tree->draft[index - 1U].kind) entry += 1;
        if (entry < open->entry) continue;
        if (nth >= run->count) {
            nth -= run->count;
            continue;
        }
        for (uint32_t child = 0; child < run->child; child += 1) {
            open->before += node->of.branch.sizes[child];
        }
        open->node = node->of.branch.children[run->child];
        open->level = (uint8_t)(open->level + 1U);
        open->entry = run->entry;
        open->nth = (uint8_t)nth;
        is_found = true;
    }
    BK_ASSERT(is_found);
}

uint32_t bk_bracket_rest_key(const bk_bracket_tree *tree, bk_bracket_left open) {
    BK_ASSERT(open.level < tree->levels);
    while (open.level + 1U < tree->levels) rest_down(tree, &open);
    const bk_bracket_node *leaf = &tree->nodes[open.node];
    BK_ASSERT(open.entry < leaf->rest_count);
    uint32_t key = open.before;
    for (uint32_t item = 0; item <= leaf->of.leaf.rest[open.entry]; item += 1) {
        key += bk_bracket_item_gap(leaf->of.leaf.items[item]);
    }
    return key;
}

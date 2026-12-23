#include "language/bracket_state.h"

#include "base/assert.h"
#include "edit/brackets.h"
#include "language/bracket_rest.h"
#include "language/bracket_tree.h"
#include "rules/bracket_kinds.h"
#include "rules/grammar.h"

#include <stdbool.h>
#include <stddef.h>
#include <stdint.h>

// The open brackets while a branch is read. The keys of the ones that it opened go from its start.
typedef struct state_run {
    const bk_bracket_kind *kinds; // Of all the languages.
    uint32_t depth;
    uint16_t opens[BK_BRACKETS_DEPTH_MAX];
    uint32_t keys[BK_BRACKETS_DEPTH_MAX];
} state_run;

// What happened to them in some node.
typedef struct state_facts {
    uint32_t low; // How many were never closed.
    uint32_t top; // At most so many were open at once.
    uint32_t unmet_count;
    uint16_t unmet[BK_BRACKET_UNMET_MAX];
    bool is_full; // Some bracket was text, because it was too deep.
    bool is_lost; // More kinds closed nothing than fit in `unmet`.
} state_facts;

// A branch while it is read.
typedef struct state_frame {
    uint32_t node;
    uint32_t child; // The next one.
    uint32_t start; // The last key before the branch, and before that child.
    uint32_t at;
    uint32_t depth; // How many were open before it, and which ones.
    uint16_t was[BK_BRACKETS_DEPTH_MAX];
    state_facts facts;
} state_frame;

// Whether a branch would do the same after these. It looked at the last ones, so they have to be
// the same. It did not find something to close in the others, so it must not be there now either.
static bool state_fits(const bk_bracket_state *state, const state_run *run) {
    BK_ASSERT(run->depth <= BK_BRACKETS_DEPTH_MAX);
    if (!state->is_known || state->looked > run->depth) return false;
    BK_ASSERT(state->unmet_count <= BK_BRACKET_UNMET_MAX);
    if (state->is_full && run->depth != state->depth) return false;
    if (run->depth + state->height > BK_BRACKETS_DEPTH_MAX) return false;
    const uint32_t below = run->depth - state->looked;
    for (uint32_t index = 0; index < state->looked; index += 1) {
        if (state->looked_kinds[index] != run->opens[below + index]) return false;
    }
    for (uint32_t index = 0; index < state->unmet_count; index += 1) {
        const bk_bracket_kind *close = &run->kinds[state->unmet[index]];
        for (uint32_t open = 0; open < below; open += 1) {
            if (bk_bracket_closes(close, &run->kinds[run->opens[open]])) return false;
        }
    }
    return true;
}

// The one of a branch, or NULL if it has no place.
static bk_bracket_state *state_look(const bk_bracket_tree *tree, uint32_t node) {
    const uint32_t place = tree->nodes[node].state;
    BK_ASSERT(place <= tree->states_top);
    BK_ASSERT(tree->states_top <= tree->states_max);
    return place == 0 ? NULL : &tree->states[place - 1U];
}

// Facts ------------------------------------------------------------------------------------------

static void facts_unmet(state_facts *facts, uint16_t kind) {
    BK_ASSERT(kind != BK_BRACKET_NONE);
    BK_ASSERT(facts->unmet_count <= BK_BRACKET_UNMET_MAX);
    for (uint32_t index = 0; index < facts->unmet_count; index += 1) {
        if (facts->unmet[index] == kind) return;
    }
    if (facts->unmet_count == BK_BRACKET_UNMET_MAX) {
        facts->is_lost = true;
        return;
    }
    facts->unmet[facts->unmet_count] = kind;
    facts->unmet_count += 1;
}

// What happened in a child happened in its branch too.
static void facts_add(state_facts *facts, const state_facts *child) {
    BK_ASSERT(child->low <= child->top);
    BK_ASSERT(child->top <= BK_BRACKETS_DEPTH_MAX);
    if (child->low < facts->low) facts->low = child->low;
    if (child->top > facts->top) facts->top = child->top;
    if (child->is_full) facts->is_full = true;
    if (child->is_lost) facts->is_lost = true;
    for (uint32_t index = 0; index < child->unmet_count; index += 1) {
        facts_unmet(facts, child->unmet[index]);
    }
}

// Reading ----------------------------------------------------------------------------------------

static void run_open(state_run *run, state_facts *facts, uint16_t kind, uint32_t key) {
    BK_ASSERT(run->depth <= BK_BRACKETS_DEPTH_MAX);
    BK_ASSERT(key > 0);
    if (run->depth == BK_BRACKETS_DEPTH_MAX) {
        facts->is_full = true;
        return;
    }
    run->opens[run->depth] = kind;
    run->keys[run->depth] = key;
    run->depth += 1;
    if (run->depth > facts->top) facts->top = run->depth;
}

static void run_close(state_run *run, state_facts *facts, uint16_t kind) {
    const bk_bracket_kind *close = &run->kinds[kind];
    BK_ASSERT(close->is_close);
    BK_ASSERT(run->depth <= BK_BRACKETS_DEPTH_MAX);
    uint32_t index = run->depth;
    while (index > 0 && !bk_bracket_closes(close, &run->kinds[run->opens[index - 1U]])) index -= 1;
    if (index == 0) {
        facts_unmet(facts, kind);
        return;
    }
    run->depth = index - 1U;
    if (run->depth < facts->low) facts->low = run->depth;
}

// The items of a leaf, or only the ones of its rest if none of them is too deep.
static void run_leaf(
    state_run *run, state_facts *facts, const bk_bracket_node *leaf, uint32_t before) {
    BK_ASSERT(leaf->is_rest_known);
    BK_ASSERT(leaf->count <= BK_BRACKET_LEAF_MAX);
    const bool plays_rest = run->depth + leaf->height <= BK_BRACKETS_DEPTH_MAX;
    if (plays_rest && run->depth + leaf->height > facts->top)
        facts->top = run->depth + leaf->height;
    uint32_t key = before;
    uint32_t entry = 0;
    for (uint32_t at = 0; at < leaf->count; at += 1) {
        const uint32_t item = leaf->of.leaf.items[at];
        key += bk_bracket_item_gap(item);
        if (plays_rest) {
            if (entry == leaf->rest_count) return;
            if (leaf->of.leaf.rest[entry] != at) continue;
            entry += 1;
        }
        const uint16_t kind = (uint16_t)bk_bracket_item_kind(item);
        if (kind == BK_BRACKET_NONE) continue;
        if (run->kinds[kind].is_close) {
            run_close(run, facts, kind);
        } else {
            run_open(run, facts, kind, key);
        }
    }
}

// A branch that was read before with brackets like these.
static void run_state(
    state_run *run, state_facts *facts, const bk_bracket_state *state, uint32_t before) {
    BK_ASSERT(state->is_known);
    BK_ASSERT(state->looked <= run->depth);
    state_facts own = {.low = run->depth - state->looked,
        .top = run->depth + state->height,
        .unmet_count = state->unmet_count,
        .is_full = state->is_full};
    for (uint32_t index = 0; index < state->unmet_count; index += 1) {
        own.unmet[index] = state->unmet[index];
    }
    facts_add(facts, &own);
    BK_ASSERT(own.low + state->left <= BK_BRACKETS_DEPTH_MAX);
    for (uint32_t index = 0; index < state->left; index += 1) {
        run->opens[own.low + index] = state->left_kinds[index];
        run->keys[own.low + index] = before + state->left_keys[index];
    }
    run->depth = own.low + state->left;
}

static void frame_start(state_frame *frame, const state_run *run, uint32_t node, uint32_t before) {
    BK_ASSERT(run->depth <= BK_BRACKETS_DEPTH_MAX);
    frame->node = node;
    frame->child = 0;
    frame->start = before;
    frame->at = before;
    frame->depth = run->depth;
    for (uint32_t index = 0; index < run->depth; index += 1) frame->was[index] = run->opens[index];
    frame->facts = (state_facts){.low = run->depth, .top = run->depth};
    BK_ASSERT(frame->facts.low <= frame->facts.top);
}

// Keeps what a branch did, once it is read.
static void frame_keep(bk_bracket_tree *tree, const state_frame *frame, const state_run *run) {
    const state_facts *facts = &frame->facts;
    BK_ASSERT(facts->low <= run->depth);
    BK_ASSERT(facts->low <= frame->depth);
    if (tree->nodes[frame->node].state == 0) bk_bracket_tree_state_take(tree, frame->node);
    bk_bracket_state *state = state_look(tree, frame->node);
    if (state == NULL) return;
    state->is_known = !facts->is_lost;
    state->is_lost = facts->is_lost;
    if (facts->is_lost) return;
    state->is_full = facts->is_full;
    state->depth = frame->depth;
    state->height = facts->top - frame->depth;
    state->looked = frame->depth - facts->low;
    state->left = run->depth - facts->low;
    state->unmet_count = facts->unmet_count;
    for (uint32_t index = 0; index < state->looked; index += 1) {
        state->looked_kinds[index] = frame->was[facts->low + index];
    }
    for (uint32_t index = 0; index < state->left; index += 1) {
        state->left_kinds[index] = run->opens[facts->low + index];
        state->left_keys[index] = run->keys[facts->low + index] - frame->start;
    }
    for (uint32_t index = 0; index < facts->unmet_count; index += 1) {
        state->unmet[index] = facts->unmet[index];
    }
}

// Reads a branch, and the ones below it that were not read with brackets like these.
static void state_read(bk_bracket_tree *tree, state_run *run, bk_bracket_child branch) {
    state_frame frames[BK_BRACKET_LEVELS_MAX];
    uint32_t level = branch.level;
    BK_ASSERT(level + 1U < tree->levels);
    BK_ASSERT(tree->levels <= BK_BRACKET_LEVELS_MAX);
    frame_start(&frames[level], run, branch.node, 0);
    for (;;) {
        state_frame *frame = &frames[level];
        const bk_bracket_node *node = &tree->nodes[frame->node];
        if (frame->child == node->count) {
            frame_keep(tree, frame, run);
            if (level == branch.level) return;
            level -= 1;
            facts_add(&frames[level].facts, &frame->facts);
            continue;
        }
        const uint32_t child = node->of.branch.children[frame->child];
        const uint32_t before = frame->at;
        frame->at += node->of.branch.sizes[frame->child];
        frame->child += 1;
        if (level + 2U == tree->levels) {
            run_leaf(run, &frame->facts, &tree->nodes[child], before);
            continue;
        }
        const bk_bracket_state *state = state_look(tree, child);
        if (state != NULL && state_fits(state, run)) {
            run_state(run, &frame->facts, state, before);
            continue;
        }
        level += 1;
        frame_start(&frames[level], run, child, before);
    }
}

const bk_bracket_state *bk_bracket_state_of(
    bk_bracket_tree *tree, bk_bracket_child branch, const bk_bracket_left *opens, uint32_t depth) {
    BK_ASSERT(branch.level + 1U < tree->levels);
    BK_ASSERT(tree->nodes[branch.node].is_rest_known);
    BK_ASSERT(depth <= BK_BRACKETS_DEPTH_MAX);
    const bk_bracket_state *state = state_look(tree, branch.node);
    if (state != NULL && state->is_lost) return NULL;
    state_run run;
    run.kinds = tree->languages->bracket_kinds.kinds;
    run.depth = depth;
    for (uint32_t index = 0; index < depth; index += 1) run.opens[index] = opens[index].kind;
    if (state != NULL && state_fits(state, &run)) return state;
    state_read(tree, &run, branch);
    state = state_look(tree, branch.node);
    return state != NULL && state->is_known ? state : NULL;
}

#include "language/bracket_items.h"

#include "base/arena.h"
#include "base/memory.h"
#include "base/result.h"
#include "blinky.h"
#include "blinky_grammars.h"
#include "edit/brackets.h"
#include "language/bracket_rest.h"
#include "language/bracket_tree.h"
#include "rules/bracket_kinds.h"
#include "rules/grammar.h"
#include "rules/names.h"
#include "test.h"
#include "text/app.h"

#include <stdbool.h>
#include <stddef.h>
#include <stdint.h>
#include <stdlib.h>
#include <string.h>

void bracket_items_open(bracket_items *self, uint32_t items_max, uint64_t seed) {
    *self = (bracket_items){.random = {.state = seed}};
    const blk_grammar *grammars[] = {blk_grammar_plaintext(), blk_grammar_html(), blk_grammar_vb()};
    const blk_allocator allocator = app_allocator(&self->memory);
    TEST_CHECK(bk_languages_create(&allocator, grammars, 3, &self->languages) == BK_OK);
    bk_arena arena = bk_arena_measure();
    (void)bk_bracket_tree_create(&arena, self->languages, items_max);
    self->place_bytes = arena.used_bytes;
    self->place = aligned_alloc(64, (size_t)((self->place_bytes + 63U) / 64U * 64U));
    TEST_CHECK(self->place != NULL);
    arena = bk_arena_open(self->place, self->place_bytes);
    self->tree = bk_bracket_tree_create(&arena, self->languages, items_max);
    bk_arena_seal(&arena);
    bk_bracket_tree_clear(&self->tree);
}

void bracket_items_close(bracket_items *self) {
    bk_memory_allow(self->place, self->place_bytes);
    free(self->place);
    bk_languages_destroy(self->languages);
    TEST_CHECK(self->memory.alive == 0);
}

uint32_t bracket_items_kind(const bracket_items *self, uint32_t language, const char *text) {
    const bk_name name = {.text = (const uint8_t *)text, .size = (uint32_t)strlen(text)};
    const uint32_t found = bk_names_find(&self->languages->names, name);
    TEST_CHECK(found != BK_NAME_NONE);
    const uint32_t kind = bk_bracket_kind_of(self->languages, language, found);
    TEST_CHECK(kind != BK_BRACKET_NONE);
    return kind;
}

// Changes -----------------------------------------------------------------------------------------

static uint32_t items_take(bracket_items *self, uint32_t limit) {
    TEST_CHECK(limit > 0);
    return test_random_next(&self->random) % limit;
}

// The brackets that the tree lost, because they had no room, go from the list too.
static void items_lose(bracket_items *self) {
    uint32_t count = 0;
    while (count < self->count && self->list[count].key <= self->tree.size) count += 1;
    if (self->tree.is_cut) self->count = count;
    self->tree.is_cut = false;
}

void bracket_items_change(
    bracket_items *self, uint32_t start, uint32_t end, uint32_t size, uint32_t chance) {
    TEST_CHECK(start <= end && end <= self->size);
    static bracket_item after[ITEMS_MAX];
    uint32_t first = 0;
    while (first < self->count && self->list[first].key < start + 1U) first += 1;
    uint32_t last = first;
    while (last < self->count && self->list[last].key < end + 1U) last += 1;
    const uint32_t left = self->count - last;
    for (uint32_t index = 0; index < left; index += 1) {
        after[index] = self->list[last + index];
        after[index].key = after[index].key - end + start + size;
    }
    bk_bracket_edit edit = bk_bracket_tree_begin(&self->tree, start + 1U, end + 1U);
    const uint32_t language = items_take(self, 10) == 0 ? items_take(self, 3) : 0;
    const bk_bracket_list *kinds = &self->languages->bracket_kinds.lists[language];
    self->count = first;
    self->size = self->size - (end - start) + size;
    bool has_room = true;
    for (uint32_t at = 0; at < size && has_room; at += 1) {
        if (items_take(self, 100) >= chance || self->count + left + 1U >= ITEMS_MAX) continue;
        const bracket_item item = {
            .key = start + at + 1U, .kind = kinds->first + items_take(self, kinds->count)};
        const bk_bracket_put put = {
            .key = item.key, .kind = item.kind, .lead = BK_BRACKET_LEAD_UNKNOWN};
        has_room = bk_bracket_tree_put(&edit, &put);
        if (!has_room) break;
        self->list[self->count] = item;
        self->count += 1;
    }
    if (has_room) has_room = bk_bracket_tree_end(&edit, start + size + 1U);
    if (!has_room) {
        bk_bracket_tree_cut(&self->tree, start + 1U);
        self->tree.is_cut = false;
        self->count = first;
        return;
    }
    for (uint32_t index = 0; index < left; index += 1)
        self->list[self->count + index] = after[index];
    self->count += left;
    items_lose(self);
}

void bracket_items_clear(bracket_items *self) {
    bk_bracket_tree_clear(&self->tree);
    self->count = 0;
    self->size = 0;
}

void bracket_items_step(bracket_items *self) {
    const uint32_t start = items_take(self, self->size + 1U);
    uint32_t spans[2]; // What goes, and what comes.
    for (uint32_t index = 0; index < 2U; index += 1) {
        const uint32_t size = items_take(self, 20);
        spans[index] = items_take(self, 3);
        if (size > 10) spans[index] = items_take(self, 40);
        if (size > 17) spans[index] = items_take(self, 1500);
        if (size == 19) spans[index] = items_take(self, 12000);
    }
    const uint32_t gone = spans[0] < self->size - start ? spans[0] : self->size - start;
    // Closing brackets that nothing opens are many here, so most texts have few of any kind.
    static const uint32_t chances[] = {0, 1, 4, 30, 90};
    bracket_items_change(self, start, start + gone, spans[1], chances[items_take(self, 5)]);
}

// Checks ------------------------------------------------------------------------------------------

typedef struct items_rest {
    uint32_t kinds[ITEMS_MAX];
    uint32_t count;
    uint32_t height;
} items_rest;

// The rest of some items of the list, as the file of the tree says it, one by one.
static void items_rest_of(
    const bracket_items *self, uint32_t first, uint32_t last, items_rest *rest) {
    rest->count = 0;
    rest->height = 0;
    uint32_t open = 0;
    for (uint32_t index = first; index < last; index += 1) {
        const uint32_t kind = self->list[index].kind;
        const bk_bracket_kind *own = bk_bracket_kind_at(self->languages, kind);
        uint32_t at = rest->count;
        while (own->is_close && at > 0) {
            const bk_bracket_kind *before = bk_bracket_kind_at(
                self->languages, rest->kinds[at - 1U]);
            if (before->is_close) at = 0;
            if (before->is_close || bk_bracket_closes(own, before)) break;
            at -= 1;
        }
        if (own->is_close && at > 0) {
            open -= rest->count - at + 1U;
            rest->count = at - 1U;
            continue;
        }
        rest->kinds[rest->count] = kind;
        rest->count += 1;
        open += own->is_close ? 0U : 1U;
        if (open > rest->height) rest->height = open;
    }
}

typedef struct items_walk {
    uint32_t key;
    uint32_t index; // In the list.
    uint32_t nodes;
} items_walk;

static void items_check_rest(const bracket_items *self, const bk_bracket_node *node, bool is_leaf,
    uint32_t first, uint32_t last) {
    if (!node->is_rest_known) return;
    static items_rest rest;
    items_rest_of(self, first, last, &rest);
    if (node->rest_count == BK_BRACKET_REST_NONE) {
        TEST_CHECK(!is_leaf && node->height == UINT8_MAX);
        return;
    }
    TEST_CHECK(node->height == (rest.height > UINT8_MAX ? UINT8_MAX : rest.height) ||
               (!is_leaf && node->height > rest.height));
    uint32_t at = 0;
    for (uint32_t entry = 0; entry < node->rest_count; entry += 1) {
        const bk_bracket_run run = bk_bracket_rest_at(node, is_leaf, entry);
        TEST_CHECK(run.count > 0);
        for (uint32_t nth = 0; nth < run.count; nth += 1) {
            TEST_CHECK(at < rest.count && rest.kinds[at] == run.kind);
            at += 1;
        }
    }
    TEST_CHECK(at == rest.count);
}

// A kind that opens and that nothing in `unmet` closes, for the brackets that a branch only looked
// at to find that it could not close them.
static uint32_t items_kind_below(const bracket_items *self, const bk_bracket_state *state) {
    for (uint32_t kind = 1; kind < self->languages->bracket_kinds.count; kind += 1) {
        const bk_bracket_kind *open = bk_bracket_kind_at(self->languages, kind);
        bool is_good = !open->is_close;
        for (uint32_t index = 0; index < state->unmet_count && is_good; index += 1) {
            const bk_bracket_kind *close = bk_bracket_kind_at(self->languages, state->unmet[index]);
            is_good = !bk_bracket_closes(close, open);
        }
        if (is_good) return kind;
    }
    TEST_CHECK(false);
    return BK_BRACKET_NONE;
}

// What a branch did, against its items one by one. `before` is the last key before it.
static void items_check_state(const bracket_items *self, const bk_bracket_node *node,
    uint32_t before, uint32_t first, uint32_t last) {
    if (!node->is_rest_known || node->state == 0) return;
    const bk_bracket_state *state = &self->tree.states[node->state - 1U];
    if (!state->is_known) return;
    uint32_t kinds[BK_BRACKETS_DEPTH_MAX];
    uint32_t keys[BK_BRACKETS_DEPTH_MAX] = {0};
    uint32_t depth = state->depth;
    TEST_CHECK(depth <= BK_BRACKETS_DEPTH_MAX && state->looked <= depth);
    const uint32_t below = depth - state->looked;
    const uint32_t filler = below > 0 ? items_kind_below(self, state) : BK_BRACKET_NONE;
    for (uint32_t index = 0; index < depth; index += 1) {
        kinds[index] = index < below ? filler : state->looked_kinds[index - below];
    }
    uint32_t low = depth;
    for (uint32_t index = first; index < last; index += 1) {
        const bracket_item item = self->list[index];
        const bk_bracket_kind *own = bk_bracket_kind_at(self->languages, item.kind);
        if (!own->is_close) {
            TEST_CHECK(depth < BK_BRACKETS_DEPTH_MAX || state->is_full);
            if (depth == BK_BRACKETS_DEPTH_MAX) continue;
            kinds[depth] = item.kind;
            keys[depth] = item.key;
            depth += 1;
            TEST_CHECK(depth <= state->depth + state->height);
            continue;
        }
        uint32_t at = depth;
        while (at > 0 &&
               !bk_bracket_closes(own, bk_bracket_kind_at(self->languages, kinds[at - 1U]))) {
            at -= 1;
        }
        if (at == 0) continue;
        depth = at - 1U;
        if (depth < low) low = depth;
    }
    TEST_CHECK(low == below);
    TEST_CHECK(depth == below + state->left);
    for (uint32_t index = 0; index < state->left; index += 1) {
        TEST_CHECK(kinds[below + index] == state->left_kinds[index]);
        TEST_CHECK(keys[below + index] == before + state->left_keys[index]);
    }
}

static void items_check_leaf(
    const bracket_items *self, const bk_bracket_node *leaf, items_walk *walk) {
    const uint32_t first = walk->index;
    for (uint32_t at = 0; at < leaf->count; at += 1) {
        const uint32_t item = leaf->of.leaf.items[at];
        TEST_CHECK(bk_bracket_item_gap(item) > 0);
        walk->key += bk_bracket_item_gap(item);
        if (bk_bracket_item_kind(item) == BK_BRACKET_NONE) continue;
        TEST_CHECK(walk->index < self->count);
        TEST_CHECK(self->list[walk->index].key == walk->key);
        TEST_CHECK(self->list[walk->index].kind == bk_bracket_item_kind(item));
        walk->index += 1;
    }
    items_check_rest(self, leaf, true, first, walk->index);
}

// A branch, once all below it was looked at.
typedef struct items_level {
    uint32_t node;
    uint32_t next;
    uint32_t key;   // Where it starts, and its last child.
    uint32_t first; // Its first item in the list.
    uint32_t key_child;
    bool is_last;
} items_level;

void bracket_items_check(bracket_items *self) {
    const bk_bracket_tree *tree = &self->tree;
    items_walk walk = {.key = 0};
    items_level levels[BK_BRACKET_LEVELS_MAX] = {{.node = tree->root, .is_last = true}};
    uint32_t level = 0;
    uint32_t states = 0;
    walk.nodes = 1;
    for (bool is_done = false; !is_done;) {
        items_level *own = &levels[level];
        const bk_bracket_node *node = &tree->nodes[own->node];
        const bool is_leaf = level + 1U == tree->levels;
        if (is_leaf) {
            TEST_CHECK(own->is_last || node->count >= BK_BRACKET_LEAF_MAX / 2U);
            TEST_CHECK(node->count > 0 || level == 0);
            TEST_CHECK(node->count <= BK_BRACKET_LEAF_MAX);
            items_check_leaf(self, node, &walk);
        } else {
            const uint32_t min = own->is_last ? 1U : BK_BRACKET_BRANCH_MAX / 2U;
            TEST_CHECK(node->count >= (level == 0 ? 2U : min));
            TEST_CHECK(node->count <= BK_BRACKET_BRANCH_MAX);
            if (own->next > 0) {
                TEST_CHECK(walk.key - own->key_child == node->of.branch.sizes[own->next - 1U]);
            }
            if (own->next < node->count) {
                own->key_child = walk.key;
                const bool is_last = own->is_last && own->next + 1U == node->count;
                levels[level + 1U] = (items_level){.node = node->of.branch.children[own->next],
                    .key = walk.key,
                    .first = walk.index,
                    .is_last = is_last};
                own->next += 1;
                level += 1;
                walk.nodes += 1;
                continue;
            }
            items_check_rest(self, node, false, own->first, walk.index);
            items_check_state(self, node, own->key, own->first, walk.index);
            if (node->state > 0) states += 1;
        }
        is_done = level == 0;
        if (!is_done) level -= 1;
    }
    TEST_CHECK(walk.index == self->count);
    TEST_CHECK(walk.key == tree->size);
    TEST_CHECK(walk.nodes == tree->nodes_top - tree->nodes_free);
    uint32_t states_free = 0;
    for (uint32_t at = tree->states_free; at > 0;) {
        const bk_bracket_state *state = &tree->states[at - 1U];
        bk_memory_allow(state, sizeof(*state)); // Only its first bytes say which one is next.
        at = state->depth;
        bk_memory_forbid(state, sizeof(*state));
        states_free += 1;
    }
    TEST_CHECK(states == tree->states_top - states_free);
}

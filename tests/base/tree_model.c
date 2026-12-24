#include "base/tree_model.h"

#include "base/arena.h"
#include "base/memory.h"
#include "base/tree.h"
#include "base/tree_check.h"
#include "base/tree_nodes.h"
#include "test.h"

#include <stdalign.h>
#include <stdbool.h>
#include <stdint.h>
#include <string.h>

#define MODEL_LETTERS_MAX 3000U
#define MODEL_VERSIONS_MAX 4U
#define MODEL_NODES_STEP 64U
#define MODEL_NODES_MAX 1024U
#define MODEL_BLOCK_BYTES (1U << 20U)
#define MODEL_CHECK_EVERY 16U

// Each letter is its slot. What it adds to each sum comes from that number alone.
typedef struct version {
    uint32_t root;
    uint32_t count;
    uint32_t letters[MODEL_LETTERS_MAX];
} version;

typedef struct model {
    bk_arena arena;
    bk_tree_nodes nodes;
    version now;
    version old[MODEL_VERSIONS_MAX];
    version clip; // What was cut last, if it was a tree.
    version scratch;
    uint32_t slot_next;
    uint32_t place_last;
} model;

typedef struct source {
    const uint8_t *bytes;
    uint32_t count;
    uint32_t at;
} source;

static uint32_t source_take(source *from, uint32_t limit) {
    uint32_t value = 0;
    for (uint32_t step = 0; step < 2; step += 1) {
        const uint8_t byte = from->at < from->count ? from->bytes[from->at] : 0;
        value = (value << 8U) | byte;
        from->at += 1;
    }
    return value % limit;
}

static bk_tree_sums letter_sums(uint32_t slot) {
    return (bk_tree_sums){.of = {1U, slot % 5U == 0 ? 1U : 0U, slot % 3U, 1U + (slot % 2U)}};
}

static bk_tree_sums letters_sums(const uint32_t *letters, uint32_t count) {
    bk_tree_sums total = {.of = {0}};
    for (uint32_t index = 0; index < count; index += 1) {
        const bk_tree_sums one = letter_sums(letters[index]);
        for (uint32_t sum = 0; sum < BK_TREE_SUMS; sum += 1) total.of[sum] += one.of[sum];
    }
    return total;
}

static void sums_check_equal(const bk_tree_sums *left, const bk_tree_sums *right) {
    for (uint32_t sum = 0; sum < BK_TREE_SUMS; sum += 1) {
        TEST_CHECK(left->of[sum] == right->of[sum]);
    }
}

static void item_check(const bk_tree_item *item, const uint32_t *letters) {
    const uint32_t count = item->sums.of[0];
    for (uint32_t index = 0; index < count; index += 1) {
        TEST_CHECK(letters[index] == item->slot + index);
    }
    const bk_tree_sums expected = letters_sums(letters, count);
    sums_check_equal(&item->sums, &expected);
}

// Reads the whole tree, one item after the other.
static void version_check(const bk_tree_nodes *nodes, const version *expected) {
    tree_check(nodes, expected->root);
    const bk_tree_sums total = bk_tree_total(nodes, expected->root);
    TEST_CHECK(total.of[0] == expected->count);
    TEST_CHECK(bk_tree_size(nodes, expected->root) == expected->count);
    TEST_CHECK((expected->root == BK_TREE_NONE) == (expected->count == 0));
    bk_tree_sums before = {.of = {0}};
    while (before.of[0] < expected->count) {
        const bk_tree_goal goal = {.sum = 0, .target = before.of[0], .ends_inside = false};
        const bk_tree_found found = bk_tree_find(nodes, expected->root, &goal);
        sums_check_equal(&found.before, &before);
        TEST_CHECK(found.item.sums.of[0] <= expected->count - before.of[0]);
        item_check(&found.item, &expected->letters[before.of[0]]);
        before = bk_tree_sums_add(&before, &found.item.sums);
    }
    sums_check_equal(&total, &before);
}

// Finds a place with any of the sums, and looks at whether another item would be better.
static void find_check(const model *self, source *from) {
    const version *now = &self->now;
    if (now->count == 0) return;
    const bk_tree_sums total = letters_sums(now->letters, now->count);
    const uint32_t sum = source_take(from, BK_TREE_SUMS);
    const bk_tree_goal goal = {
        .sum = sum,
        .target = source_take(from, total.of[sum] + 1U),
        .ends_inside = source_take(from, 2) == 1,
    };
    const bk_tree_found found = bk_tree_find(&self->nodes, now->root, &goal);
    if (goal.sum == 0) {
        const bk_tree_spot spot = bk_tree_find_spot(
            &self->nodes, now->root, goal.target, goal.ends_inside);
        TEST_CHECK(spot.slot == found.item.slot);
        TEST_CHECK(spot.start == found.before.of[0]);
        TEST_CHECK(spot.size == found.item.sums.of[0]);
    }
    const uint32_t begin = found.before.of[0];
    const uint32_t end = begin + found.item.sums.of[0];
    TEST_CHECK(end <= now->count);
    const bk_tree_sums before = letters_sums(now->letters, begin);
    sums_check_equal(&found.before, &before);
    item_check(&found.item, &now->letters[begin]);

    const uint32_t reach = goal.ends_inside ? goal.target : goal.target + 1U;
    const uint32_t after = before.of[sum] + found.item.sums.of[sum];
    TEST_CHECK(begin == 0 || before.of[sum] < reach);
    TEST_CHECK(end == now->count || after >= reach);
}

static void version_release(model *self, version *old) {
    bk_tree_release(&self->nodes, old->root);
    old->root = BK_TREE_NONE;
    old->count = 0;
}

static bool room_make(model *self, uint32_t added) {
    bk_tree_nodes_reclaim(&self->nodes, 8);
    const uint32_t needed = bk_tree_nodes_needed(&self->nodes, self->now.root, added);
    if (self->nodes.count_free >= needed) return true;
    if (self->nodes.count_total < MODEL_NODES_MAX) {
        bk_tree_nodes_add(&self->nodes, &self->arena, MODEL_NODES_STEP);
        return true;
    }
    for (uint32_t index = 0; index < MODEL_VERSIONS_MAX; index += 1) {
        version_release(self, &self->old[index]);
    }
    bk_tree_nodes_reclaim(&self->nodes, MODEL_NODES_MAX);
    return self->nodes.count_free >= needed;
}

static void letters_replace(
    version *now, uint32_t start, uint32_t end, const uint32_t *letters, uint32_t count) {
    const uint32_t after = now->count - end;
    (void)memmove(&now->letters[start + count], &now->letters[end], after * sizeof(uint32_t));
    if (count > 0) (void)memcpy(&now->letters[start], letters, count * sizeof(uint32_t));
    now->count = start + count + after;
}

// What was removed has to be what the array had there. A tree is kept to enter again later.
static void removed_check(
    model *self, uint32_t tree, const bk_tree_run *run, uint32_t start, uint32_t count) {
    version *cut = &self->scratch;
    cut->root = tree;
    cut->count = count;
    if (count > 0) {
        (void)memcpy(cut->letters, &self->now.letters[start], count * sizeof(uint32_t));
    }
    if (tree != BK_TREE_NONE) {
        TEST_CHECK(run->count == 0);
        version_check(&self->nodes, cut);
        version_release(self, &self->clip);
        self->clip = *cut;
        return;
    }
    uint32_t at = 0;
    for (uint32_t index = 0; index < run->count; index += 1) {
        TEST_CHECK(run->items[index].sums.of[0] <= count - at);
        item_check(&run->items[index], &cut->letters[at]);
        at += run->items[index].sums.of[0];
    }
    TEST_CHECK(at == count);
}

static void model_replace(
    model *self, uint32_t start, uint32_t end, const bk_tree_item *item, const version *tree) {
    static uint32_t entering[MODEL_LETTERS_MAX];
    uint32_t count = 0;
    if (item != NULL) {
        count = item->sums.of[0];
        for (uint32_t index = 0; index < count; index += 1) entering[index] = item->slot + index;
    }
    if (tree != NULL) {
        count = tree->count;
        (void)memcpy(entering, tree->letters, count * sizeof(uint32_t));
    }
    version *now = &self->now;
    const uint32_t root_entering = tree != NULL ? tree->root : BK_TREE_NONE;
    if (now->count - (end - start) + count > MODEL_LETTERS_MAX) return;
    if (!room_make(self, root_entering)) return;

    const uint32_t needed = bk_tree_nodes_needed(&self->nodes, now->root, root_entering);
    const uint32_t free_before = self->nodes.count_free;
    const bk_tree_change change = {
        .start = letters_sums(now->letters, start),
        .end = letters_sums(now->letters, end),
        .item = item,
        .tree = root_entering,
    };
    bk_tree_retain(&self->nodes, root_entering);
    bk_tree_run run;
    const uint32_t removed = bk_tree_replace(&self->nodes, &now->root, &change, &run);
    TEST_CHECK(self->nodes.count_free + needed >= free_before);
    removed_check(self, removed, &run, start, end - start);
    letters_replace(now, start, end, entering, count);
    self->place_last = start + count;
}

static void model_insert(model *self, source *from, bool continues) {
    const uint32_t count = 1U + source_take(from, continues ? 3 : 40);
    // Somebody who types writes one slot after the other. The rest leaves a gap.
    if (!continues) self->slot_next += 1;
    const uint32_t slot = self->slot_next;
    self->slot_next += count;
    uint32_t letters[40];
    for (uint32_t index = 0; index < count; index += 1) letters[index] = slot + index;
    const bk_tree_item item = {.slot = slot, .sums = letters_sums(letters, count)};
    const uint32_t size = self->now.count;
    const bool stays = continues && self->place_last <= size;
    const uint32_t start = stays ? self->place_last : source_take(from, size + 1U);
    const uint32_t removable = size - start < 8U ? size - start : 8U;
    const uint32_t end = start + (continues ? 0 : source_take(from, removable + 1U));
    model_replace(self, start, end, &item, NULL);
}

static void model_remove(model *self, source *from, uint32_t count_max) {
    const uint32_t size = self->now.count;
    const uint32_t start = source_take(from, size + 1U);
    const uint32_t rest = size - start;
    const uint32_t limit = rest < count_max ? rest : count_max;
    model_replace(self, start, start + source_take(from, limit + 1U), NULL, NULL);
}

static void model_paste(model *self, source *from) {
    if (self->clip.root == BK_TREE_NONE) return;
    static version pasted;
    pasted = self->clip;
    // It stays alive while it enters, also if the change cuts another tree.
    bk_tree_retain(&self->nodes, pasted.root);
    const uint32_t start = source_take(from, self->now.count + 1U);
    const uint32_t end = start + source_take(from, self->now.count - start + 1U);
    model_replace(self, start, end, NULL, &pasted);
    bk_tree_release(&self->nodes, pasted.root);
}

static void model_version(model *self, source *from) {
    version *old = &self->old[source_take(from, MODEL_VERSIONS_MAX)];
    version_release(self, old);
    if (source_take(from, 4) == 0) return;
    *old = self->now;
    bk_tree_retain(&self->nodes, old->root);
}

static void model_check(const model *self) {
    version_check(&self->nodes, &self->now);
    version_check(&self->nodes, &self->clip);
    for (uint32_t index = 0; index < MODEL_VERSIONS_MAX; index += 1) {
        version_check(&self->nodes, &self->old[index]);
    }
}

static void model_step(model *self, source *from) {
    const uint32_t action = source_take(from, 16);
    if (action < 6) {
        model_insert(self, from, true);
    } else if (action < 10) {
        model_insert(self, from, false);
    } else if (action < 12) {
        model_remove(self, from, 30);
    } else if (action == 12) {
        model_remove(self, from, MODEL_LETTERS_MAX);
    } else if (action == 13) {
        model_paste(self, from);
    } else {
        model_version(self, from);
    }
    find_check(self, from);
}

void tree_model_run(const uint8_t *actions, uint32_t action_bytes) {
    static alignas(BK_ARENA_ALIGNMENT_BYTES_MAX) uint8_t block[MODEL_BLOCK_BYTES];
    static model self;
    self = (model){.arena = bk_arena_open(block, MODEL_BLOCK_BYTES), .slot_next = 1};
    self.nodes = bk_tree_nodes_empty();
    bk_tree_nodes_add(&self.nodes, &self.arena, MODEL_NODES_STEP);
    self.now.root = BK_TREE_NONE;
    self.clip.root = BK_TREE_NONE;
    for (uint32_t index = 0; index < MODEL_VERSIONS_MAX; index += 1) {
        self.old[index].root = BK_TREE_NONE;
    }

    source from = {.bytes = actions, .count = action_bytes, .at = 0};
    for (uint32_t step = 0; from.at < from.count; step += 1) {
        model_step(&self, &from);
        if (step % MODEL_CHECK_EVERY == 0) model_check(&self);
    }
    model_check(&self);

    // Without versions, every node is free again.
    version_release(&self, &self.now);
    version_release(&self, &self.clip);
    for (uint32_t index = 0; index < MODEL_VERSIONS_MAX; index += 1) {
        version_release(&self, &self.old[index]);
    }
    bk_tree_nodes_reclaim(&self.nodes, MODEL_NODES_MAX);
    TEST_CHECK(self.nodes.count_free == self.nodes.count_total);
    bk_memory_allow(self.arena.memory, self.arena.size_bytes);
}

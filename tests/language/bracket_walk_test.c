#include "language/bracket_walk.h"

#include "edit/brackets.h"
#include "language/bracket_items.h"
#include "language/bracket_rest.h"
#include "language/bracket_tree.h"
#include "rules/bracket_kinds.h"
#include "rules/grammar.h"
#include "test.h"

#include <stdbool.h>
#include <stddef.h>
#include <stdint.h>

static bracket_items self;

// The stack of the parser over the list, one bracket at a time.
typedef struct slow {
    uint32_t keys[BK_BRACKETS_DEPTH_MAX];
    uint32_t kinds[BK_BRACKETS_DEPTH_MAX];
    uint32_t depth;
    uint32_t next; // In the list.
} slow;

static bk_bracket_step slow_step(const slow *walk) {
    const bracket_item item = self.list[walk->next];
    bk_bracket_step step = {
        .role = BK_BRACKET_TEXT, .key = item.key, .kind = item.kind, .closed = BK_INDEX_NONE};
    const bk_bracket_kind *kind = bk_bracket_kind_at(self.languages, item.kind);
    if (!kind->is_close) {
        if (walk->depth < BK_BRACKETS_DEPTH_MAX) step.role = BK_BRACKET_OPENS;
        return step;
    }
    step.role = BK_BRACKET_UNEXPECTED;
    for (uint32_t index = 0; index < walk->depth; index += 1) {
        if (!bk_bracket_closes(kind, bk_bracket_kind_at(self.languages, walk->kinds[index])))
            continue;
        step.role = BK_BRACKET_CLOSES;
        step.closed = index;
    }
    return step;
}

static bool slow_to(slow *walk, const bk_bracket_goal *goal) {
    for (; walk->next < self.count; walk->next += 1) {
        const bk_bracket_step step = slow_step(walk);
        const bk_bracket_kind *kind = bk_bracket_kind_at(self.languages, step.kind);
        const bool is_pair = step.role == BK_BRACKET_OPENS || step.role == BK_BRACKET_CLOSES;
        if (step.key >= goal->key || (goal->is_paired && is_pair)) return true;
        if (step.role == BK_BRACKET_CLOSES && step.closed < goal->floor) return true;
        if (step.role == BK_BRACKET_UNEXPECTED && goal->unexpected != NULL &&
            bk_bracket_closes(kind, goal->unexpected)) {
            return true;
        }
        if (step.role == BK_BRACKET_CLOSES) walk->depth = step.closed;
        if (step.role != BK_BRACKET_OPENS) continue;
        walk->keys[walk->depth] = step.key;
        walk->kinds[walk->depth] = step.kind;
        walk->depth += 1;
    }
    return false;
}

static void check_same(const bk_bracket_walk *walk, const slow *expected, bool with_keys) {
    TEST_CHECK(walk->depth == expected->depth);
    for (uint32_t index = 0; index < walk->depth; index += 1) {
        TEST_CHECK(walk->opens[index].kind == expected->kinds[index]);
        if (with_keys) TEST_CHECK(bk_bracket_left_key(walk, index) == expected->keys[index]);
    }
}

static bk_bracket_goal any_goal(const bk_bracket_walk *walk) {
    bk_bracket_goal goal = {.key = UINT32_MAX};
    if (test_random_next(&self.random) % 2U == 0) {
        goal.key = 1U + (test_random_next(&self.random) % (self.size + 2U));
    }
    const uint32_t kind = test_random_next(&self.random) % 5U;
    if (kind == 0) goal.floor = test_random_next(&self.random) % (walk->depth + 1U);
    if (kind == 1) goal.floor = walk->depth;
    if (kind == 2) goal.is_paired = true;
    if (kind == 3) {
        const uint32_t open = bracket_items_kind(
            &self, 0, test_random_next(&self.random) % 2U == 0 ? "(" : "{");
        goal.unexpected = bk_bracket_kind_at(self.languages, open);
    }
    return goal;
}

// Three goals, one after another, from the start of the text.
static void check_walk(bool with_keys) {
    bk_bracket_walk walk = bk_bracket_walk_start(&self.tree);
    slow expected = {.depth = 0};
    for (uint32_t goals = 0; goals < 3U; goals += 1) {
        const bk_bracket_goal goal = any_goal(&walk);
        const bool has_stopped = bk_bracket_walk_to(&walk, &goal);
        const bool stops = slow_to(&expected, &goal);
        check_same(&walk, &expected, with_keys);
        if (!stops && !has_stopped) return;
        if (!stops) { // It may stop at what is not a bracket, after the last one.
            TEST_CHECK(bk_bracket_walk_step(&walk).kind == BK_BRACKET_NONE);
            TEST_CHECK(bk_bracket_walk_step(&walk).key >= goal.key);
            return;
        }
        TEST_CHECK(has_stopped);
        const bk_bracket_step want = slow_step(&expected);
        const bk_bracket_step step = bk_bracket_walk_step(&walk);
        if (step.kind == BK_BRACKET_NONE) {
            TEST_CHECK(step.key >= goal.key && step.key < want.key);
            continue;
        }
        TEST_CHECK(step.role == want.role && step.key == want.key);
        TEST_CHECK(step.kind == want.kind && step.closed == want.closed);
    }
}

// A question near the one before, or anywhere: it is as if it went from the start of the text.
static void check_near(uint32_t *place) {
    const uint32_t any = 1U + (test_random_next(&self.random) % (self.size + 2U));
    *place = test_random_next(&self.random) % 4U == 0
                 ? any
                 : *place + (test_random_next(&self.random) % 40U);
    if (*place > self.size + 2U) *place = any;
    const bk_bracket_goal goal = {.key = *place};
    bk_bracket_walk expected = bk_bracket_walk_start(&self.tree);
    (void)bk_bracket_walk_to(&expected, &goal);
    const bk_bracket_walk walk = bk_bracket_walk_start_near(&self.tree, *place);
    TEST_CHECK(walk.is_end == expected.is_end);
    TEST_CHECK(walk.path.before == expected.path.before);
    TEST_CHECK(walk.depth == expected.depth);
    for (uint32_t index = 0; index < walk.depth; index += 1) {
        TEST_CHECK(walk.opens[index].kind == expected.opens[index].kind);
        TEST_CHECK(bk_bracket_left_key(&walk, index) == bk_bracket_left_key(&expected, index));
    }
}

static void walks_near_the_one_before(void) {
    for (uint64_t seed = 1; seed <= 6; seed += 1) {
        bracket_items_open(&self, ITEMS_MAX * 2U, seed * 977U);
        uint32_t place = 1;
        for (uint32_t step = 0; step < 600U; step += 1) {
            bracket_items_step(&self);
            for (uint32_t walk = 0; walk < 3U; walk += 1) check_near(&place);
        }
        bracket_items_close(&self);
    }
}

static void walks_as_the_list(void) {
    for (uint64_t seed = 1; seed <= 6; seed += 1) {
        bracket_items_open(&self, ITEMS_MAX * 2U, seed * 131U);
        for (uint32_t step = 0; step < 300U; step += 1) {
            bracket_items_step(&self);
            for (uint32_t walk = 0; walk < 4U; walk += 1) check_walk(step % 4U == 0);
        }
        bracket_items_close(&self);
    }
}

// A text where almost all of them have their pair, nested up to some depth: `width` of 100 open.
static void write_nested(uint32_t count, uint32_t depth_max, uint32_t faults) {
    const uint32_t kinds[2][2] = {
        {bracket_items_kind(&self, 0, "("), bracket_items_kind(&self, 0, ")")},
        {bracket_items_kind(&self, 0, "{"), bracket_items_kind(&self, 0, "}")}};
    static uint32_t stack[ITEMS_MAX];
    uint32_t depth = 0;
    bk_bracket_edit edit = bk_bracket_tree_begin(&self.tree, 1, 1);
    for (uint32_t index = 0; index < count; index += 1) {
        const uint32_t chance = test_random_next(&self.random) % 1000U;
        const bool opens = depth == 0 || (depth < depth_max && chance % 2U == 0);
        uint32_t which = opens ? chance / 4U % 2U : stack[depth - 1U];
        if (opens) stack[depth] = which;
        depth = opens ? depth + 1U : depth - 1U;
        if (chance < faults) which = 1U - which;
        const bk_bracket_put put = {
            .key = index + 1U, .kind = kinds[which][opens ? 0 : 1], .lead = BK_BRACKET_LEAD_NONE};
        TEST_CHECK(bk_bracket_tree_put(&edit, &put));
        self.list[index] = (bracket_item){.key = put.key, .kind = put.kind};
    }
    TEST_CHECK(bk_bracket_tree_end(&edit, count + 1U));
    self.count = count;
    self.size = count;
}

// Nested as code is, with a few faults, and deeper than the parser goes.
static void walks_over_nested_ones(void) {
    static const uint32_t shapes[][2] = {
        {8, 0}, {8, 3}, {40, 1}, {149, 0}, {150, 0}, {160, 2}, {400, 0}, {3, 40}};
    for (uint32_t shape = 0; shape < sizeof(shapes) / sizeof(shapes[0]); shape += 1) {
        bracket_items_open(&self, ITEMS_MAX, shape + 1U);
        write_nested(ITEMS_MAX - 1U, shapes[shape][0], shapes[shape][1]);
        for (uint32_t walk = 0; walk < 100U; walk += 1) check_walk(walk % 10U == 0);
        bracket_items_check(&self);
        bracket_items_close(&self);
    }
}

// It gets to any place after a few nodes, and not after all the items before it.
static void a_walk_looks_at_little(void) {
    bracket_items_open(&self, ITEMS_MAX, 7);
    write_nested(ITEMS_MAX - 1U, 20, 1);
    uint32_t steps_max = 0;
    for (uint32_t key = 1; key < ITEMS_MAX; key += 97U) {
        bk_bracket_walk walk = bk_bracket_walk_start(&self.tree);
        const bk_bracket_goal goal = {.key = key};
        TEST_CHECK(bk_bracket_walk_to(&walk, &goal));
        TEST_CHECK(walk.steps > 0);
        steps_max = walk.steps > steps_max ? walk.steps : steps_max;
        // The end of the innermost pair is not far to find either.
        if (walk.depth == 0) continue;
        walk.steps = 0;
        const bk_bracket_goal closes = {.key = UINT32_MAX, .floor = 1};
        (void)bk_bracket_walk_to(&walk, &closes);
        steps_max = walk.steps > steps_max ? walk.steps : steps_max;
    }
    // All the children of a node in each level, and all the items of a leaf, before it and after.
    TEST_CHECK(steps_max < 2U * ((2U * BK_BRACKET_BRANCH_MAX) + BK_BRACKET_LEAF_MAX));
    bracket_items_close(&self);
}

int main(void) {
    static const test_case cases[] = {
        TEST_CASE(walks_as_the_list),
        TEST_CASE(walks_near_the_one_before),
        TEST_CASE(walks_over_nested_ones),
        TEST_CASE(a_walk_looks_at_little),
    };
    return test_run(cases, sizeof(cases) / sizeof(cases[0]));
}

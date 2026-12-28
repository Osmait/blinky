#include "language/bracket_state.h"

#include "edit/brackets.h"
#include "language/bracket_items.h"
#include "language/bracket_rest.h"
#include "language/bracket_tree.h"
#include "language/bracket_walk.h"
#include "test.h"

#include <stdbool.h>
#include <stdint.h>

static bracket_items self;

// Goes over all the text. Returns how many items and nodes it looked at.
static uint32_t go_over(void) {
    bk_bracket_walk walk = bk_bracket_walk_start(&self.tree);
    const bk_bracket_goal goal = {.key = UINT32_MAX};
    TEST_CHECK(!bk_bracket_walk_to(&walk, &goal));
    TEST_CHECK(walk.is_end);
    return walk.steps;
}

// Many of each kind, so many of them have no pair, and more than the parser counts are open.
static void write_any(uint32_t count) {
    static const char *const texts[] = {"(", "(", "(", "{", "{", "[", ")", "}", "}", "]"};
    bk_bracket_edit edit = bk_bracket_tree_begin(&self.tree, 1, 1);
    for (uint32_t index = 0; index < count; index += 1) {
        const uint32_t which = test_random_next(&self.random) % 10U;
        const bk_bracket_put put = {.key = (index + 1U) * 5U,
            .kind = bracket_items_kind(&self, 0, texts[which]),
            .lead = BK_BRACKET_LEAD_NONE};
        TEST_CHECK(bk_bracket_tree_put(&edit, &put));
        self.list[index] = (bracket_item){.key = put.key, .kind = put.kind};
    }
    self.size = (count * 5U) + 1U;
    TEST_CHECK(bk_bracket_tree_end(&edit, self.size));
    self.count = count;
}

// The branches keep what they did, and it is right after any edits.
static void what_is_kept_is_right(void) {
    for (uint64_t seed = 1; seed <= 6; seed += 1) {
        bracket_items_open(&self, ITEMS_MAX * 2U, seed * 57U);
        write_any(ITEMS_MAX / 2U);
        for (uint32_t step = 0; step < 300U; step += 1) {
            // All the states of before are free again, or in the end no branch would get one.
            if (step % 100U == 99U) {
                TEST_CHECK(self.tree.states_top > 0);
                bracket_items_clear(&self);
                bracket_items_check(&self);
                write_any(ITEMS_MAX / 2U);
            }
            bracket_items_step(&self);
            if (step % 3U != 0) (void)go_over();
            bracket_items_check(&self);
        }
        bracket_items_close(&self);
    }
}

// A letter moves the brackets after it, and nothing is read again for it.
static void a_letter_keeps_all(void) {
    bracket_items_open(&self, ITEMS_MAX, 3);
    write_any(ITEMS_MAX - 1U);
    (void)go_over();
    TEST_CHECK(self.tree.states_top > 1);
    for (uint32_t step = 0; step < 200U; step += 1) {
        const uint32_t at = test_random_next(&self.random) % self.size;
        bracket_items_change(&self, at, at, 1, 0);
        for (uint32_t place = 0; place < self.tree.states_top; place += 1) {
            TEST_CHECK(self.tree.states[place].is_known || self.tree.states[place].is_lost);
        }
        bracket_items_check(&self);
    }
    bracket_items_close(&self);
}

// After the first time it looks at a few nodes, although no rest is short enough to be played.
static void the_second_time_is_short(void) {
    bracket_items_open(&self, ITEMS_MAX, 11);
    write_any(ITEMS_MAX - 1U);
    (void)go_over();
    uint32_t steps_max = 0;
    for (uint32_t step = 0; step < 200U; step += 1) {
        // One more bracket, or one less.
        const uint32_t at = test_random_next(&self.random) % self.size;
        bracket_items_change(&self, at, at + (step % 2U), 1U - (step % 2U), 100);
        const uint32_t steps = go_over();
        steps_max = steps > steps_max ? steps : steps_max;
    }
    TEST_CHECK(self.tree.levels == 3);
    TEST_CHECK(self.tree.nodes[self.tree.root].count < BK_BRACKET_BRANCH_MAX);
    TEST_CHECK(steps_max <= BK_BRACKET_BRANCH_MAX);
    bracket_items_check(&self);
    bracket_items_close(&self);
}

// After other brackets it does another thing, and each one is what the items say.
static void after_others_it_is_read_again(void) {
    bracket_items_open(&self, ITEMS_MAX, 5);
    write_any(ITEMS_MAX - 1U);
    bk_bracket_rest_settle(&self.tree);
    TEST_CHECK(self.tree.levels == 3);
    const bk_bracket_child branch = {
        .node = self.tree.nodes[self.tree.root].of.branch.children[0], .level = 1};
    static const char *const texts[] = {"(", "{", "["};
    bk_bracket_left opens[BK_BRACKETS_DEPTH_MAX];
    for (uint32_t round = 0; round < 300U; round += 1) {
        const uint32_t depth = test_random_next(&self.random) % (BK_BRACKETS_DEPTH_MAX + 1U);
        const uint32_t kinds = 1U + (round % 3U); // With fewer of them, more close nothing.
        for (uint32_t index = 0; index < depth; index += 1) {
            const char *text = texts[test_random_next(&self.random) % kinds];
            opens[index] = (bk_bracket_left){.kind = (uint16_t)bracket_items_kind(&self, 0, text)};
        }
        const bk_bracket_state *state = bk_bracket_state_of(&self.tree, branch, opens, depth);
        TEST_CHECK(state != NULL && state->is_known);
        TEST_CHECK(state->looked <= depth);
        const uint32_t kept = depth - state->looked;
        for (uint32_t index = kept; index < depth; index += 1) {
            TEST_CHECK(state->looked_kinds[index - kept] == opens[index].kind);
        }
        bracket_items_check(&self);
        // The same ones again are not read.
        TEST_CHECK(bk_bracket_state_of(&self.tree, branch, opens, depth) == state);
    }
    bracket_items_close(&self);
}

int main(void) {
    static const test_case cases[] = {
        TEST_CASE(what_is_kept_is_right),
        TEST_CASE(a_letter_keeps_all),
        TEST_CASE(the_second_time_is_short),
        TEST_CASE(after_others_it_is_read_again),
    };
    return test_run(cases, sizeof(cases) / sizeof(cases[0]));
}

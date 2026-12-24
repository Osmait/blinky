#include "language/bracket_tree.h"

#include "language/bracket_items.h"
#include "test.h"

#include <stdbool.h>
#include <stdint.h>

static bracket_items self;

// Any edit leaves the same brackets as a list of them, and nodes that are half full.
static void edits_as_the_list(void) {
    for (uint64_t seed = 1; seed <= 6; seed += 1) {
        bracket_items_open(&self, ITEMS_MAX * 2U, seed);
        for (uint32_t step = 0; step < 1500U; step += 1) {
            bracket_items_step(&self);
            if (step % 8U == 0 || step < 50U) bracket_items_check(&self);
        }
        bracket_items_check(&self);
        bracket_items_close(&self);
    }
}

// Without room the last ones go, and never one before the edit.
static void without_room_the_last_ones_go(void) {
    for (uint32_t items_max = 1; items_max < 3000U; items_max = (items_max * 2U) + 7U) {
        bracket_items_open(&self, items_max, items_max);
        uint32_t most = 0;
        for (uint32_t step = 0; step < 600U; step += 1) {
            bracket_items_step(&self);
            bracket_items_check(&self);
            most = self.count > most ? self.count : most;
        }
        TEST_CHECK(most >= items_max);
        bracket_items_close(&self);
    }
}

// An edit that ends before its time takes out what it did not look at: those have the gaps of the
// old text, and would be before their place, in lines that the owner of the tree goes on knowing.
static void an_edit_without_room_leaves_nothing_after_it(void) {
    bracket_items_open(&self, 100, 5);
    const uint32_t kind = bracket_items_kind(&self, 0, "(");
    bracket_items_change(&self, 0, 0, 100, 5);
    bk_bracket_edit edit = bk_bracket_tree_begin(&self.tree, 20, 20);
    bk_bracket_put put = {.key = 20, .kind = kind, .lead = BK_BRACKET_LEAD_UNKNOWN};
    while (bk_bracket_tree_put(&edit, &put)) put.key += 1;
    TEST_CHECK(self.tree.is_cut);
    TEST_CHECK(self.tree.size == put.key - 1U);
    // The same if there is no room for the gap after the edit.
    bk_bracket_tree_clear(&self.tree);
    self.count = 0;
    self.size = 0;
    uint32_t end = 1;
    do {
        bk_bracket_tree_clear(&self.tree);
        edit = bk_bracket_tree_begin(&self.tree, 1, 1);
        put = (bk_bracket_put){.key = 9, .kind = kind, .lead = BK_BRACKET_LEAD_UNKNOWN};
        TEST_CHECK(bk_bracket_tree_put(&edit, &put));
        TEST_CHECK(bk_bracket_tree_end(&edit, 10));
        edit = bk_bracket_tree_begin(&self.tree, 5, 5);
        put.key = 5;
        TEST_CHECK(bk_bracket_tree_put(&edit, &put));
        end += 100000;
    } while (bk_bracket_tree_end(&edit, end));
    TEST_CHECK(self.tree.size < end);
    TEST_CHECK(self.tree.size == edit.key);
    bk_bracket_tree_clear(&self.tree);
    bracket_items_close(&self);
}

// So many as it was made for always have room, even with every node half empty.
static void it_has_room_for_all_that_it_says(void) {
    bracket_items_open(&self, 5000U, 3);
    for (uint32_t round = 0; round < 6U; round += 1) {
        while (self.count < 5000U) {
            const uint32_t at = test_random_next(&self.random) % (self.size + 1U);
            const uint32_t before = self.count;
            bracket_items_change(&self, at, at, 1, 100);
            TEST_CHECK(self.count == before + 1U);
        }
        bracket_items_check(&self);
        // Most of them go, one by one and far from each other.
        while (self.count > 1500U) {
            const uint32_t at = test_random_next(&self.random) % self.size;
            bracket_items_change(&self, at, at + 1U, 0, 0);
        }
        bracket_items_check(&self);
    }
    bracket_items_close(&self);
}

// A text that is read from its start fills its nodes.
static void nodes_are_full_at_first(void) {
    bracket_items_open(&self, ITEMS_MAX, 5);
    for (uint32_t at = 0; at < 19000U; at += 10) bracket_items_change(&self, at, at, 10, 100);
    bracket_items_check(&self);
    TEST_CHECK(self.count == 19000U);
    TEST_CHECK(self.tree.nodes_top - self.tree.nodes_free <= (19000U / 100U) + 12U);
    bracket_items_close(&self);
}

// The same brackets in the same places leave the rests as they were, also when others move.
static void the_same_brackets_change_nothing(void) {
    bracket_items_open(&self, ITEMS_MAX, 9);
    bracket_items_change(&self, 0, 0, 9000, 30);
    bracket_items_check(&self);
    const uint32_t kind = bracket_items_kind(&self, 0, "(");
    bracket_items_change(&self, 500, 510, 0, 0);
    bk_bracket_edit edit = bk_bracket_tree_begin(&self.tree, 501, 501);
    const bk_bracket_put put = {.key = 505, .kind = kind, .lead = BK_BRACKET_LEAD_UNKNOWN};
    TEST_CHECK(bk_bracket_tree_put(&edit, &put));
    TEST_CHECK(bk_bracket_tree_end(&edit, 511));
    for (uint32_t node = 0; node < self.tree.nodes_top; node += 1) {
        self.tree.nodes[node].is_rest_known = true;
    }
    edit = bk_bracket_tree_begin(&self.tree, 501, 511);
    const bk_bracket_put moved = {.key = 506, .kind = kind, .lead = BK_BRACKET_LEAD_UNKNOWN};
    TEST_CHECK(bk_bracket_tree_put(&edit, &moved));
    TEST_CHECK(bk_bracket_tree_end(&edit, 512));
    for (uint32_t node = 0; node < self.tree.nodes_top; node += 1) {
        TEST_CHECK(self.tree.nodes[node].is_rest_known);
    }
    bracket_items_close(&self);
}

// Lines whose indentation changed are forgotten in their leaf, and nowhere else.
static void leads_are_forgotten_by_line(void) {
    bracket_items_open(&self, ITEMS_MAX, 9);
    bracket_items_change(&self, 0, 0, 1000, 100);
    for (uint32_t node = 0; node < self.tree.nodes_top; node += 1) self.tree.nodes[node].lead = 4;
    bk_bracket_tree_forget_leads(&self.tree, 250, 420);
    for (uint32_t key = 1; key <= 1000U; key += 1) {
        const bk_bracket_path path = bk_bracket_tree_seek(&self.tree, key);
        const uint32_t lead = bk_bracket_path_leaf(&self.tree, &path)->lead;
        TEST_CHECK((lead == BK_BRACKET_LEAD_UNKNOWN) == (key > 200 && key <= 500));
    }
    TEST_CHECK(self.tree.nodes[self.tree.root].lead == BK_BRACKET_LEAD_UNKNOWN);
    bracket_items_close(&self);
}

int main(void) {
    static const test_case cases[] = {
        TEST_CASE(edits_as_the_list),
        TEST_CASE(without_room_the_last_ones_go),
        TEST_CASE(an_edit_without_room_leaves_nothing_after_it),
        TEST_CASE(it_has_room_for_all_that_it_says),
        TEST_CASE(nodes_are_full_at_first),
        TEST_CASE(the_same_brackets_change_nothing),
        TEST_CASE(leads_are_forgotten_by_line),
    };
    return test_run(cases, sizeof(cases) / sizeof(cases[0]));
}

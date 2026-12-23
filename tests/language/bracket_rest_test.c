#include "language/bracket_rest.h"

#include "language/bracket_items.h"
#include "language/bracket_tree.h"
#include "rules/bracket_kinds.h"
#include "test.h"

#include <stdbool.h>
#include <stdint.h>
#include <string.h>

static bracket_items self;

// Each letter of a text is a bracket of plain text.
static void write_all(const char *text) {
    const uint32_t size = (uint32_t)strlen(text);
    bk_bracket_edit edit = bk_bracket_tree_begin(&self.tree, 1, 1);
    for (uint32_t at = 0; at < size; at += 1) {
        const char letter[2] = {text[at], 0};
        const bk_bracket_put put = {.key = at + 1U,
            .kind = bracket_items_kind(&self, 0, letter),
            .lead = BK_BRACKET_LEAD_NONE};
        TEST_CHECK(bk_bracket_tree_put(&edit, &put));
    }
    TEST_CHECK(bk_bracket_tree_end(&edit, size + 1U));
}

static void check_rest(const char *text, const char *rest, uint32_t height) {
    bracket_items_open(&self, 1000, 1);
    write_all(text);
    bk_bracket_rest_settle(&self.tree);
    const bk_bracket_node *root = &self.tree.nodes[self.tree.root];
    TEST_CHECK(bk_bracket_rest_count(root) == strlen(rest));
    TEST_CHECK(root->height == height);
    for (uint32_t entry = 0; entry < strlen(rest); entry += 1) {
        const char letter[2] = {rest[entry], 0};
        const bk_bracket_run run = bk_bracket_rest_at(root, true, entry);
        TEST_CHECK(run.count == 1 && run.kind == bracket_items_kind(&self, 0, letter));
    }
    bracket_items_close(&self);
}

static void rests_of_small_texts(void) {
    check_rest("", "", 0);
    check_rest("({[]})", "", 3);
    check_rest("({[]}", "(", 3);
    check_rest("{()]}", "{]}", 2); // The `]` may close one from before, and take the `{` with it.
    check_rest("{(}", "", 2);
    check_rest(")(", ")(", 1);
    check_rest("(])(", "(])(", 2);
    check_rest("(])()", "(])", 2);
}

// After any edits each node has the rest of its brackets, and an open one of a rest says where it
// is.
static void rests_after_edits(void) {
    for (uint64_t seed = 1; seed <= 6; seed += 1) {
        bracket_items_open(&self, ITEMS_MAX * 2U, seed * 77U);
        for (uint32_t step = 0; step < 800U; step += 1) {
            bracket_items_step(&self);
            if (step % 3U != 0) continue;
            bk_bracket_rest_settle(&self.tree);
            for (uint32_t level = 0, node = self.tree.root; level < self.tree.levels; level += 1) {
                TEST_CHECK(self.tree.nodes[node].is_rest_known);
                if (level + 1U < self.tree.levels)
                    node = self.tree.nodes[node].of.branch.children[0];
            }
            if (step % 9U == 0) bracket_items_check(&self);
        }
        bracket_items_close(&self);
    }
}

// Many that open in a row are one run, and each one is found.
static void open_brackets_of_a_run(void) {
    bracket_items_open(&self, ITEMS_MAX, 1);
    const uint32_t open = bracket_items_kind(&self, 0, "(");
    const uint32_t close = bracket_items_kind(&self, 0, ")");
    bk_bracket_edit edit = bk_bracket_tree_begin(&self.tree, 1, 1);
    // Pairs, and one of each 41 that stays open.
    for (uint32_t key = 1; key <= 3977U; key += 1) {
        const bk_bracket_put put = {.key = key,
            .kind = key % 41U == 0 || key % 41U % 2U == 1U ? open : close,
            .lead = BK_BRACKET_LEAD_NONE};
        TEST_CHECK(bk_bracket_tree_put(&edit, &put));
    }
    TEST_CHECK(bk_bracket_tree_end(&edit, 3978));
    bk_bracket_rest_settle(&self.tree);
    const bk_bracket_node *root = &self.tree.nodes[self.tree.root];
    TEST_CHECK(self.tree.levels > 2);
    TEST_CHECK(bk_bracket_rest_count(root) == 1);
    const bk_bracket_run run = bk_bracket_rest_at(root, false, 0);
    TEST_CHECK(run.kind == open && run.count == 3977U / 41U);
    for (uint32_t nth = 0; nth < run.count; nth += 1) {
        const bk_bracket_left left = {
            .node = self.tree.root, .kind = run.kind, .nth = (uint8_t)nth};
        TEST_CHECK(bk_bracket_rest_key(&self.tree, left) == (nth + 1U) * 41U);
    }
    bracket_items_close(&self);
}

int main(void) {
    static const test_case cases[] = {
        TEST_CASE(rests_of_small_texts),
        TEST_CASE(rests_after_edits),
        TEST_CASE(open_brackets_of_a_run),
    };
    return test_run(cases, sizeof(cases) / sizeof(cases[0]));
}

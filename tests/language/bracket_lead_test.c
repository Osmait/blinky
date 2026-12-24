#include "language/bracket_lead.h"

#include "base/result.h"
#include "base/tree_nodes.h"
#include "base/units.h"
#include "language/bracket_pairs.h"
#include "language/bracket_tree.h"
#include "language/bracket_world.h"
#include "test.h"
#include "text/app.h"
#include "text/blocks.h"
#include "text/document.h"
#include "text/positions.h"
#include "text/reader.h"

#include <stdint.h>
#include <string.h>

static bracket_world self;

static uint32_t lead_of(uint32_t line, uint32_t tab_size) {
    const bk_reader reader = bk_document_reader(self.document);
    return bk_bracket_lead_line(&reader, bk_reader_line(&reader, (bk_line){line}), tab_size);
}

static void spaces_and_tabs(void) {
    bracket_world_open(&self, "a\n  a\n\ta\n   \ta\n \t \ta\n\n  \t\n", 10);
    const uint32_t expected[2][5] = {{0, 2, 4, 4, 8}, {0, 2, 3, 6, 6}};
    for (uint32_t line = 0; line < 5U; line += 1) {
        TEST_CHECK(lead_of(line, 4) == expected[0][line]);
        TEST_CHECK(lead_of(line, 3) == expected[1][line]);
    }
    // Lines without a letter have none.
    TEST_CHECK(lead_of(5, 4) == BK_BRACKET_LEAD_NONE);
    TEST_CHECK(lead_of(6, 4) == BK_BRACKET_LEAD_NONE);
    TEST_CHECK(lead_of(7, 4) == BK_BRACKET_LEAD_NONE);
    bracket_world_close(&self);
}

// The lines between two of them, read one by one.
static void lead_check(uint32_t first, uint32_t last) {
    const bk_reader reader = bk_document_reader(self.document);
    const bk_bracket_lead_text text = {.reader = &reader, .tab_size = self.pairs.tab_size};
    uint32_t least = BK_BRACKET_LEAD_NONE;
    for (uint32_t line = first; line <= last; line += 1) {
        const uint32_t lead = lead_of(line, self.pairs.tab_size);
        if (lead < least) least = lead;
    }
    const uint32_t from = bk_line_start(&reader, (bk_line){first}).of[BK_SUM_BYTES] + 1U;
    const uint32_t to = bk_line_start(&reader, (bk_line){last}).of[BK_SUM_BYTES] + 1U;
    TEST_CHECK(bk_bracket_lead_between(&self.pairs.tree, &text, from, to) == least);
}

static void every_range_as_line_by_line(void) {
    static char text[200000];
    test_random random = {.state = 5};
    uint32_t size = 0;
    for (uint32_t line = 0; line < 5000U; line += 1) {
        const uint32_t base = (line / 500U % 2U) * 20U;
        const uint32_t spaces = base + (test_random_next(&random) % 9U);
        for (uint32_t index = 0; index < spaces; index += 1) text[size + index] = ' ';
        size += spaces;
        // Some stretches have no brackets, and some lines are blank.
        const char *rest = line / 700U % 2U == 0 ? "f(x);" : "word";
        if (test_random_next(&random) % 6U == 0) rest = "";
        const uint32_t rest_bytes = (uint32_t)strlen(rest);
        memcpy(&text[size], rest, rest_bytes);
        size += rest_bytes;
        text[size] = '\n';
        size += 1;
    }
    text[size] = 0;
    bracket_world_open(&self, text, 20000);
    for (uint32_t round = 0; round < 40U; round += 1) {
        TEST_CHECK(bracket_world_run(&self));
        for (uint32_t each = 0; each < 30U; each += 1) {
            const uint32_t first = test_random_next(&random) % self.pairs.lines;
            const uint32_t left = self.pairs.lines - first;
            lead_check(first, first + (test_random_next(&random) % left));
        }
        lead_check(0, self.pairs.lines - 1U);
        TEST_CHECK(self.pairs.tree.nodes[self.pairs.tree.root].lead != BK_BRACKET_LEAD_UNKNOWN);
        const bk_reader reader = bk_document_reader(self.document);
        const uint32_t at = test_random_next(&random) % bk_reader_end(&reader).of[BK_SUM_BYTES];
        const char *const texts[] = {"(\n  ", "", "\n{", "   ", "\n x"};
        if (round % 5U == 4U) bk_bracket_pairs_tab_size(&self.pairs, 1U + (round % 7U));
        app_edit(self.document, at, at + (round % 3U), texts[round % 5U]);
    }
    bracket_world_close(&self);
}

// The nodes that are whole inside of a range answer without reading their lines: with a text where
// only the lines of the middle are others, the answer is still what the tree knew.
static void only_the_ends_are_read(void) {
    static const char line_text[] = "      (a)\n";
    static char text[40000];
    for (uint32_t at = 0; at < 20000U; at += 1) text[at] = line_text[at % 10U];
    bracket_world_open(&self, text, 8000);
    TEST_CHECK(bracket_world_run(&self));
    lead_check(0, 1999);
    for (uint32_t at = 3000; at < 17000U; at += 10U) text[at] = 'a';
    app_memory memory = {.allocations = 0};
    bk_document *other = app_document(&memory, text, 100000);
    const bk_reader reader = bk_document_reader(other);
    const bk_bracket_lead_text read = {.reader = &reader, .tab_size = 4};
    for (uint32_t line = 1; line < 200U; line += 1) {
        TEST_CHECK(bk_bracket_lead_between(
                       &self.pairs.tree, &read, (line * 10U) + 1U, 19901U - (line * 10U)) == 6);
    }
    TEST_CHECK(bk_document_destroy(other) == BK_OK);
    bracket_world_close(&self);
}

// A bracket may be a letter of several bytes, and what is after its first byte is not a place. The
// tree is the one of a text with `(` and two letters where the other text has a bracket of three.
static void brackets_of_several_bytes(void) {
    static const char line_texts[2][9] = {"    (aa\n", "    \xe3\x80\x8c\n"};
    static char texts[2][8001];
    for (uint32_t at = 0; at < 8000U; at += 1) {
        texts[0][at] = line_texts[0][at % 8U];
        texts[1][at] = line_texts[1][at % 8U];
    }
    bracket_world_open(&self, texts[0], 8000);
    TEST_CHECK(bracket_world_run(&self));
    app_memory memory = {.allocations = 0};
    bk_document *other = app_document(&memory, texts[1], 100000);
    const bk_reader reader = bk_document_reader(other);
    const bk_bracket_lead_text read = {.reader = &reader, .tab_size = 4};
    for (uint32_t first = 0; first < 990U; first += 7U) {
        for (uint32_t last = first; last < 1000U; last += 11U) {
            TEST_CHECK(bk_bracket_lead_between(
                           &self.pairs.tree, &read, (first * 8U) + 1U, (last * 8U) + 1U) == 4);
        }
    }
    TEST_CHECK(bk_document_destroy(other) == BK_OK);
    bracket_world_close(&self);
}

// An edit of blanks changes no bracket, and the nodes forget what they knew of its lines.
static void blanks_change_the_least(void) {
    static const char line_text[] = "      (a)\n";
    static char text[20001];
    for (uint32_t at = 0; at < 20000U; at += 1) text[at] = line_text[at % 10U];
    bracket_world_open(&self, text, 8000);
    TEST_CHECK(bracket_world_run(&self));
    lead_check(0, 1999);
    for (uint32_t round = 0; round < 40U; round += 1) {
        const uint32_t at = 10000U + (round * 990U % 9000U);
        const uint64_t version = self.pairs.version;
        app_edit(self.document, at, at + 5U, "");
        if (round % 2U == 0) TEST_CHECK(bracket_world_run(&self));
        bk_bracket_pairs_ready(&self.pairs);
        lead_check(0, 1999);
        app_edit(self.document, at, at, "     ");
        if (round % 2U == 0) TEST_CHECK(bracket_world_run(&self));
        bk_bracket_pairs_ready(&self.pairs);
        lead_check(0, 1999);
        TEST_CHECK(self.pairs.version == version);
    }
    bracket_world_close(&self);
}

// The same after the last bracket that is known, before the next one is read.
static void blanks_after_the_last_bracket(void) {
    bracket_world_open(&self, "        (\n      a\n      a\n      a\n      )\n      a", 100);
    uint32_t lines = 3;
    TEST_CHECK(!bk_bracket_pairs_run(&self.pairs, &lines));
    TEST_CHECK(self.pairs.lines_known == 3U);
    lead_check(0, 2);
    app_edit(self.document, 10, 14, "");
    bk_bracket_pairs_ready(&self.pairs);
    lead_check(0, 2);
    TEST_CHECK(bracket_world_run(&self));
    lead_check(0, 5);
    TEST_CHECK(lead_of(1, 4) == 2U);
    bracket_world_close(&self);
}

int main(void) {
    const test_case cases[] = {TEST_CASE(spaces_and_tabs), TEST_CASE(every_range_as_line_by_line),
        TEST_CASE(only_the_ends_are_read), TEST_CASE(blanks_change_the_least),
        TEST_CASE(brackets_of_several_bytes), TEST_CASE(blanks_after_the_last_bracket)};
    return test_run(cases, sizeof(cases) / sizeof(cases[0]));
}

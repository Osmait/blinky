#include "language/bracket_guides.h"

#include "language/bracket_find.h"
#include "language/bracket_world.h"
#include "rules/grammar.h"
#include "test.h"

#include <stdbool.h>
#include <stddef.h>
#include <stdint.h>

static bracket_world self;

static const bk_bracket_guides_options all = {.line_first = 0,
    .active = BK_INDEX_NONE,
    .has_inactive = true,
    .highlights_active = true,
    .across = BK_BRACKET_ACROSS_ALL};

typedef struct expected_guide {
    uint32_t line;
    uint32_t visible;
    bool is_across;
    bool is_top;
    bool is_active;
} expected_guide;

static void guides_are(
    const bk_bracket_guides_options *options, const expected_guide *expected, uint32_t count) {
    bk_bracket_pair pairs[16];
    bk_bracket_guide guides[32];
    bk_bracket_found_pairs room = {.pairs = pairs, .max = 16};
    bk_bracket_found_guides found = {.guides = guides, .max = 32};
    bk_bracket_guides(&self.pairs, options, &room, &found);
    TEST_CHECK(!found.has_more);
    TEST_CHECK(found.count == count);
    for (uint32_t index = 0; index < count; index += 1) {
        TEST_CHECK(guides[index].line == expected[index].line);
        TEST_CHECK(guides[index].visible == expected[index].visible);
        TEST_CHECK(guides[index].is_across == expected[index].is_across);
        TEST_CHECK(guides[index].is_top == expected[index].is_top);
        TEST_CHECK(guides[index].is_active == expected[index].is_active);
    }
}

static void open_text(const char *text) {
    bracket_world_open(&self, text, 100);
    TEST_CHECK(bracket_world_run(&self));
}

// The drawings in the comments of `getLinesBracketGuides`.
static void the_shapes_of_a_pair(void) {
    bk_bracket_guides_options options = all;
    options.line_last = 2;
    open_text("{\n  a\n}");
    const expected_guide straight[] = {{0, 1, false, false, false}, {1, 1, false, false, false}};
    guides_are(&options, straight, 2);
    bracket_world_close(&self);
    open_text("    {\na\n    }");
    const expected_guide aside[] = {{0, 1, false, false, false}, {0, 1, true, false, false},
        {1, 1, false, false, false}, {2, 1, true, true, false}};
    guides_are(&options, aside, 4);
    bracket_world_close(&self);
    // With text before the closing one, the guide goes to the bottom of its line.
    open_text("{\n  a\n  b}");
    const expected_guide low[] = {{0, 1, false, false, false}, {1, 1, false, false, false},
        {2, 1, false, false, false}, {2, 1, true, false, false}};
    guides_are(&options, low, 4);
    options.line_first = 1;
    options.line_last = 1;
    // As in Monaco, the last line has none of a pair that goes on after it, unless it has text.
    guides_are(&options, &low[1], 1);
    bracket_world_close(&self);
}

static void only_the_active_one(void) {
    open_text("{\n  {\n    a\n  }\n}");
    bk_bracket_guides_options options = all;
    options.line_last = 4;
    options.active = 8;
    options.has_inactive = false;
    const expected_guide inner[] = {{1, 3, false, false, true}, {2, 3, false, false, true}};
    guides_are(&options, inner, 2);
    options.highlights_active = false;
    const expected_guide pale[] = {{1, 3, false, false, false}, {2, 3, false, false, false}};
    guides_are(&options, pale, 2);
    options.active = BK_INDEX_NONE;
    guides_are(&options, NULL, 0);
    bracket_world_close(&self);
}

// One in a line starts after a bracket and ends at the other.
static void a_pair_in_one_line(void) {
    open_text("a(b) (");
    bk_bracket_pair pairs[4];
    bk_bracket_guide guide;
    bk_bracket_found_pairs room = {.pairs = pairs, .max = 4};
    bk_bracket_found_guides found = {.guides = &guide, .max = 1};
    bk_bracket_guides_options options = all;
    bk_bracket_guides(&self.pairs, &options, &room, &found);
    TEST_CHECK(found.count == 1 && guide.is_across);
    TEST_CHECK(guide.from == 2 && guide.to == 3 && guide.visible == 0);
    options.across = BK_BRACKET_ACROSS_ACTIVE;
    bk_bracket_guides(&self.pairs, &options, &room, &found);
    TEST_CHECK(found.count == 0);
    options.active = 2;
    bk_bracket_guides(&self.pairs, &options, &room, &found);
    TEST_CHECK(found.count == 1);
    bracket_world_close(&self);
}

static void without_room_it_says_so(void) {
    open_text("{\n{\n{\n}\n}\n}");
    bk_bracket_pair pairs[3];
    bk_bracket_guide guides[16];
    bk_bracket_guides_options options = all;
    options.line_last = 5;
    for (uint32_t max = 0; max < 16U; max += 1) {
        bk_bracket_found_pairs room = {.pairs = pairs, .max = 3};
        bk_bracket_found_guides found = {.guides = guides, .max = max};
        bk_bracket_guides(&self.pairs, &options, &room, &found);
        TEST_CHECK(found.has_more == (max < 9U));
        TEST_CHECK(found.count == (max < 9U ? max : 9U));
    }
    bk_bracket_found_pairs room = {.pairs = pairs, .max = 2};
    bk_bracket_found_guides found = {.guides = guides, .max = 16};
    bk_bracket_guides(&self.pairs, &options, &room, &found);
    TEST_CHECK(found.has_more && found.count == 8U);
    bracket_world_close(&self);
}

int main(void) {
    const test_case cases[] = {TEST_CASE(the_shapes_of_a_pair), TEST_CASE(only_the_active_one),
        TEST_CASE(a_pair_in_one_line), TEST_CASE(without_room_it_says_so)};
    return test_run(cases, sizeof(cases) / sizeof(cases[0]));
}

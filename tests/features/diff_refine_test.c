#include "features/diff_refine.h"

#include "base/arena.h"
#include "base/memory.h"
#include "features/diff_side.h"
#include "features/diff_world.h"
#include "test.h"

#include <stdbool.h>
#include <stddef.h>
#include <stdint.h>
#include <stdlib.h>

#define FOUND_MAX 16U

typedef struct found_details {
    bk_diff_detail items[FOUND_MAX];
    uint32_t count;
    uint32_t raw; // How many came before, as the shortest ones.
    bool is_full;
    bool is_late;
} found_details;

typedef struct refine_try {
    const char *texts[BK_DIFF_SIDES];
    bk_diff_pair lines;
    bk_diff_refine_options options;
    uint32_t units_max;
    uint64_t steps;
} refine_try;

static found_details refine_all(const refine_try *what) {
    diff_world world;
    world_open(&world, what->texts[0], what->texts[1]);
    if (what->steps > 0) world.steps.left = what->steps;
    void *memory = aligned_alloc(64, 1U << 20U);
    TEST_CHECK(memory != NULL);
    bk_arena arena = bk_arena_open(memory, 1U << 20U);
    const uint32_t units_max = what->units_max > 0 ? what->units_max : 1000;
    bk_diff_refine refine = bk_diff_refine_create(&arena, units_max, 100, 100);
    refine.options = what->options;
    bk_diff_refine_open(&refine, &world.align, world.lines.texts, &what->lines, &world.steps);
    found_details found = {.count = 0};
    for (uint32_t call = 0; call < 10000U; call += 1) {
        bk_diff_detail detail = {0};
        uint32_t work = 3;
        const bk_diff_refine_answer answer = bk_diff_refine_run(
            &refine, &world.align, &world.steps, &work, &detail);
        if (answer == BK_DIFF_REFINE_END) break;
        if (answer == BK_DIFF_REFINE_MORE) continue;
        TEST_CHECK(found.count < FOUND_MAX);
        if (answer == BK_DIFF_REFINE_FOUND_RAW) {
            TEST_CHECK(found.raw == found.count);
            found.raw += 1;
        }
        found.items[found.count] = detail;
        found.count += 1;
    }
    found.is_full = refine.is_full;
    found.is_late = refine.is_late;
    bk_memory_allow(arena.memory, arena.size_bytes);
    free(memory);
    world_close(&world);
    return found;
}

// The place and the lines of each side: start, end, first line, line after the last one.
static void detail_check(
    const bk_diff_detail *detail, const uint32_t *first, const uint32_t *second) {
    const uint32_t *const expected[BK_DIFF_SIDES] = {first, second};
    for (uint32_t side = 0; side < BK_DIFF_SIDES; side += 1) {
        TEST_CHECK(detail->start[side].at == expected[side][0]);
        TEST_CHECK(detail->end[side].at == expected[side][1]);
        TEST_CHECK(detail->lines.of[side].start == expected[side][2]);
        TEST_CHECK(detail->lines.of[side].end == expected[side][3]);
    }
}

// `lineRangeMapping` of the tests of Monaco, "Simple": from the start of a line to the start of the
// next one is that line, and nothing in the other text.
static void a_line_that_is_taken_away(void) {
    const refine_try what = {.texts = {"const abc = \"helloworld\".split(\"\");\n\n",
                                 "const asciiLower = \"helloworld\".split(\"\");\n"},
        .lines = {{{.start = 1, .end = 2}, {.start = 1, .end = 1}}}};
    const found_details found = refine_all(&what);
    TEST_CHECK(found.count == 1);
    detail_check(&found.items[0], (uint32_t[]){36, 37, 1, 2}, (uint32_t[]){43, 43, 1, 1});
}

// "Empty Lines".
static void empty_lines_that_are_added(void) {
    const refine_try what = {
        .texts = {"\n", "\n\n\n"}, .lines = {{{.start = 1, .end = 1}, {.start = 1, .end = 3}}}};
    const found_details found = refine_all(&what);
    TEST_CHECK(found.count == 1);
    detail_check(&found.items[0], (uint32_t[]){1, 1, 1, 1}, (uint32_t[]){1, 3, 1, 3});
}

// At the end of the text it starts at the end of the line before, which stays.
static void lines_after_the_last_one(void) {
    const refine_try what = {
        .texts = {"a", "a\nb\nc"}, .lines = {{{.start = 1, .end = 1}, {.start = 1, .end = 3}}}};
    const found_details found = refine_all(&what);
    TEST_CHECK(found.count == 1);
    detail_check(&found.items[0], (uint32_t[]){1, 1, 1, 1}, (uint32_t[]){1, 5, 1, 3});
}

static void parts_of_a_line(void) {
    const refine_try what = {
        .texts = {"let one = fooBar;", "let two = fooBaz;"}, .lines = {{{.end = 1}, {.end = 1}}}};
    const found_details found = refine_all(&what);
    TEST_CHECK(found.count == 2);
    detail_check(&found.items[0], (uint32_t[]){4, 7, 0, 1}, (uint32_t[]){4, 7, 0, 1});
    detail_check(&found.items[1], (uint32_t[]){15, 16, 0, 1}, (uint32_t[]){15, 16, 0, 1});
    refine_try parts = what;
    parts.options.has_parts = true;
    const found_details larger = refine_all(&parts);
    TEST_CHECK(larger.count == 2);
    detail_check(&larger.items[1], (uint32_t[]){13, 16, 0, 1}, (uint32_t[]){13, 16, 0, 1});
}

// "captures short matches without changing display ranges" of the tests of Monaco.
static void the_shortest_ones_come_first(void) {
    const refine_try what = {.texts = {"a a a a", "b b b b"},
        .lines = {{{.end = 1}, {.end = 1}}},
        .options = {.has_raw = true}};
    const found_details found = refine_all(&what);
    TEST_CHECK(found.raw == 4);
    for (uint32_t at = 0; at < 4U; at += 1) {
        const uint32_t expected[] = {2U * at, (2U * at) + 1U, 0, 1};
        detail_check(&found.items[at], expected, expected);
    }
    TEST_CHECK(found.count == 5);
    detail_check(&found.items[4], (uint32_t[]){0, 7, 0, 1}, (uint32_t[]){0, 7, 0, 1});
}

static void without_room_the_lines_are_one_change(void) {
    refine_try what = {.texts = {"a\nabcd\nb", "a\nabxd\nb"},
        .lines = {{{.start = 1, .end = 2}, {.start = 1, .end = 2}}},
        .options = {.has_raw = true},
        .units_max = 4};
    const found_details found = refine_all(&what);
    TEST_CHECK(found.is_full);
    TEST_CHECK(found.raw == 1);
    TEST_CHECK(found.count == 2);
    detail_check(&found.items[0], (uint32_t[]){2, 7, 1, 2}, (uint32_t[]){2, 7, 1, 2});
    detail_check(&found.items[1], (uint32_t[]){2, 7, 1, 2}, (uint32_t[]){2, 7, 1, 2});
    what.units_max = 5;
    const found_details fits = refine_all(&what);
    TEST_CHECK(!fits.is_full);
    detail_check(&fits.items[1], (uint32_t[]){4, 5, 1, 2}, (uint32_t[]){4, 5, 1, 2});
}

static void without_steps_too(void) {
    const refine_try what = {
        .texts = {"abcd", "abxd"}, .lines = {{{.end = 1}, {.end = 1}}}, .steps = 1};
    const found_details found = refine_all(&what);
    TEST_CHECK(found.is_late);
    TEST_CHECK(!found.is_full);
    TEST_CHECK(found.count == 1);
    detail_check(&found.items[0], (uint32_t[]){0, 4, 0, 1}, (uint32_t[]){0, 4, 0, 1});
}

int main(void) {
    static const test_case cases[] = {
        TEST_CASE(a_line_that_is_taken_away),
        TEST_CASE(empty_lines_that_are_added),
        TEST_CASE(lines_after_the_last_one),
        TEST_CASE(parts_of_a_line),
        TEST_CASE(the_shortest_ones_come_first),
        TEST_CASE(without_room_the_lines_are_one_change),
        TEST_CASE(without_steps_too),
    };
    return test_run(cases, sizeof(cases) / sizeof(cases[0]));
}

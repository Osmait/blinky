#include "view/lanes.h"

#include "base/arena.h"
#include "base/result.h"
#include "base/units.h"
#include "test.h"
#include "text/app.h"
#include "text/document.h"
#include "text/marks.h"
#include "text/reader.h"
#include "view/decorations.h"

#include <stdalign.h>
#include <stdbool.h>
#include <stdint.h>

#define LINES 10U

// The lanes of Monaco.
#define LEFT 1U
#define CENTER 2U
#define RIGHT 3U

static alignas(BK_ARENA_ALIGNMENT_BYTES_MAX) uint8_t memory_of_decorations[16384];
static app_memory memory;
static bk_document *document;
static bk_decorations decorations;
static const bk_decorations_filter everybody = {.owner = 0};

// Every line has one letter, so the line `n` from one starts at the byte `2 * n - 2`.
static void lanes_open(void) {
    memory = (app_memory){.allocations = 0};
    document = app_document(&memory, "a\na\na\na\na\na\na\na\na\na", 1024);
    bk_arena arena = bk_arena_open(memory_of_decorations, sizeof(memory_of_decorations));
    decorations = bk_decorations_create(&arena, 32);
    TEST_CHECK(bk_decorations_attach(&decorations, document) == BK_OK);
}

static void lanes_close(void) {
    bk_decorations_detach(&decorations, document);
    TEST_CHECK(bk_document_destroy(document) == BK_OK);
}

static void glyph_add(uint32_t lane, uint32_t first, uint32_t last, uint32_t flags) {
    const bk_decoration_options options = {
        .range = {.start = (2U * first) - 2U, .end = (2U * last) - 2U},
        .decoration = {.paint = BK_PAINT_GLYPH, .flags = (uint8_t)flags, .lane = (uint8_t)lane}};
    bk_mark added;
    TEST_CHECK(bk_decorations_add(&decorations, &options, &added) == BK_OK);
}

static uint32_t count_get(void) {
    const bk_reader reader = bk_document_reader(document);
    return bk_lanes_of(&decorations, &reader, &everybody).count;
}

static uint32_t lanes_get(uint32_t line) {
    const bk_reader reader = bk_document_reader(document);
    const bk_lanes lanes = bk_lanes_of(&decorations, &reader, &everybody);
    return bk_lanes_at(&decorations, &reader, (bk_line){line - 1U}, &everybody, lanes.always);
}

// The tests of `glyphLanesModel.test.ts`. No lane is there the one in the center.

static void handles_empty(void) {
    lanes_open();
    TEST_CHECK(count_get() == 1);
    TEST_CHECK(lanes_get(1) == 0);
    lanes_close();
}

static void works_with_a_single_line_range(void) {
    lanes_open();
    glyph_add(LEFT, 2, 3, 0);
    TEST_CHECK(count_get() == 1);
    TEST_CHECK(lanes_get(1) == 0);
    TEST_CHECK(lanes_get(2) == 1U << LEFT);
    TEST_CHECK(lanes_get(3) == 1U << LEFT);
    TEST_CHECK(lanes_get(4) == 0);
    TEST_CHECK(lanes_get(5) == 0);
    lanes_close();
}

static void persists_ranges(void) {
    lanes_open();
    glyph_add(LEFT, 2, 3, BK_DECORATION_KEEPS_LANE);
    TEST_CHECK(count_get() == 1);
    for (uint32_t line = 1; line <= 5; line += 1) TEST_CHECK(lanes_get(line) == 1U << LEFT);
    lanes_close();
}

static void handles_overlaps(void) {
    lanes_open();
    glyph_add(LEFT, 6, 9, 0);
    glyph_add(RIGHT, 5, 7, 0);
    glyph_add(CENTER, 7, 8, 0);
    TEST_CHECK(count_get() == 3);
    TEST_CHECK(lanes_get(5) == 1U << RIGHT);
    TEST_CHECK(lanes_get(6) == ((1U << LEFT) | (1U << RIGHT)));
    TEST_CHECK(lanes_get(7) == ((1U << LEFT) | (1U << CENTER) | (1U << RIGHT)));
    TEST_CHECK(lanes_get(8) == ((1U << LEFT) | (1U << CENTER)));
    TEST_CHECK(lanes_get(9) == 1U << LEFT);
    TEST_CHECK(lanes_get(10) == 0);
    lanes_close();
}

// A lane that every line has counts also in the lines before the first one that asks for it.
static void a_lane_for_every_line_counts_before_it(void) {
    lanes_open();
    glyph_add(LEFT, 1, 1, 0);
    glyph_add(RIGHT, 9, 9, BK_DECORATION_KEEPS_LANE);
    TEST_CHECK(count_get() == 2);
    TEST_CHECK(lanes_get(1) == ((1U << LEFT) | (1U << RIGHT)));
    TEST_CHECK(lanes_get(4) == 1U << RIGHT);
    lanes_close();
}

static void only_the_ones_of_the_filter(void) {
    lanes_open();
    const bk_decoration_options ruler = {
        .range = {.start = 0, .end = 4}, .decoration = {.paint = BK_PAINT_RULER, .lane = LEFT}};
    const bk_decoration_options other = {.range = {.start = 0, .end = 4},
        .decoration = {.paint = BK_PAINT_GLYPH, .lane = RIGHT, .owner = 2}};
    bk_mark added;
    TEST_CHECK(bk_decorations_add(&decorations, &ruler, &added) == BK_OK);
    TEST_CHECK(bk_decorations_add(&decorations, &other, &added) == BK_OK);
    TEST_CHECK(lanes_get(1) == 1U << RIGHT);
    const bk_reader reader = bk_document_reader(document);
    const bk_decorations_filter mine = {.owner = 1};
    TEST_CHECK(bk_lanes_at(&decorations, &reader, (bk_line){0}, &mine, 0) == 0);
    lanes_close();
}

// Against a list of lines, as the one of Monaco.
static void any_glyphs(void) {
    test_random random = {.state = 7};
    for (uint32_t round = 0; round < 2000; round += 1) {
        uint32_t lines[LINES] = {0};
        uint32_t always = 0;
        lanes_open();
        const uint32_t glyphs = (uint32_t)(test_random_next(&random) % 8U);
        for (uint32_t index = 0; index < glyphs; index += 1) {
            const uint32_t lane = (uint32_t)(test_random_next(&random) % BK_LANES_MAX);
            const uint32_t first = (uint32_t)(test_random_next(&random) % LINES);
            const uint32_t last = first + (uint32_t)(test_random_next(&random) % (LINES - first));
            const bool is_kept = test_random_next(&random) % 6U == 0;
            glyph_add(lane, first + 1U, last + 1U, is_kept ? BK_DECORATION_KEEPS_LANE : 0);
            if (is_kept) always |= 1U << lane;
            for (uint32_t line = first; line <= last; line += 1) lines[line] |= 1U << lane;
        }
        uint32_t most = 1;
        for (uint32_t line = 0; line < LINES; line += 1) {
            uint32_t count = 0;
            for (uint32_t lane = 0; lane < BK_LANES_MAX; lane += 1)
                count += ((lines[line] | always) >> lane) & 1U;
            if (count > most) most = count;
            TEST_CHECK(lanes_get(line + 1U) == (lines[line] | always));
        }
        TEST_CHECK(count_get() == most);
        lanes_close();
    }
}

int main(void) {
    static const test_case cases[] = {
        TEST_CASE(handles_empty),
        TEST_CASE(works_with_a_single_line_range),
        TEST_CASE(persists_ranges),
        TEST_CASE(handles_overlaps),
        TEST_CASE(a_lane_for_every_line_counts_before_it),
        TEST_CASE(only_the_ones_of_the_filter),
        TEST_CASE(any_glyphs),
    };
    return test_run(cases, sizeof(cases) / sizeof(cases[0]));
}

#include "view/layers.h"

#include "base/arena.h"
#include "base/result.h"
#include "test.h"
#include "text/app.h"
#include "text/document.h"
#include "text/marks.h"
#include "view/decorations.h"

#include <stdalign.h>
#include <stdbool.h>
#include <stddef.h>
#include <stdint.h>

static alignas(BK_ARENA_ALIGNMENT_BYTES_MAX) uint8_t memory_of_layers[16384];
static app_memory memory;
static bk_document *document;
static bk_decorations decorations;
static bk_marks marks;

static void layers_open(void) {
    memory = (app_memory){.allocations = 0};
    document = app_document(&memory, "0123456789", 4096);
    bk_arena arena = bk_arena_open(memory_of_layers, sizeof(memory_of_layers));
    decorations = bk_decorations_create(&arena, 8);
    marks = bk_marks_create(&arena, 8);
    TEST_CHECK(bk_decorations_attach(&decorations, document) == BK_OK);
    TEST_CHECK(bk_marks_attach(&marks, document) == BK_OK);
    const bk_decoration_options own = {
        .range = {.start = 8, .end = 9}, .decoration = {.look = 1, .paint = BK_PAINT_BACK}};
    bk_mark added;
    TEST_CHECK(bk_decorations_add(&decorations, &own, &added) == BK_OK);
    for (uint32_t index = 0; index < 3; index += 1) {
        const bk_mark_options options = {
            .range = {.start = 3U * index, .end = (3U * index) + 2U}, .value = index};
        TEST_CHECK(bk_marks_add(&marks, &options, &added) == BK_OK);
        TEST_CHECK(added.index == index);
    }
}

static void layers_close(void) {
    bk_marks_detach(&marks, document);
    bk_decorations_detach(&decorations, document);
    TEST_CHECK(bk_document_destroy(document) == BK_OK);
}

// The starts of what is found, each one as a digit.
static uint32_t found_starts(const bk_layers *layers, bk_mark_range range, uint32_t paint) {
    bk_layers_walk walk = bk_layers_search(range, range, paint);
    bk_layers_found found = {.layer = 0};
    uint32_t starts = 0;
    uint32_t layer = 0;
    while (bk_layers_next(layers, &walk, &found)) {
        TEST_CHECK(found.layer >= layer);
        TEST_CHECK(found.range.start <= range.end && found.range.end >= range.start);
        layer = found.layer;
        starts = (10U * starts) + found.range.start;
    }
    TEST_CHECK(!bk_layers_next(layers, &walk, &found));
    return starts;
}

static void ranges_without_marks(void) {
    layers_open();
    static const bk_mark_range ranges[] = {{0, 1}, {2, 3}, {6, 9}};
    const bk_layers layers = {.decorations = &decorations,
        .layers = {{.ranges = ranges,
                       .ranges_count = 3,
                       .left_out = BK_LAYERS_NO_MARK,
                       .look = {.look = 2, .paint = BK_PAINT_BACK}},
            {.range = {.start = 3, .end = 5}, .look = {.look = 3, .paint = BK_PAINT_BACK}}},
        .count = 2};
    const bk_mark_range all = {.start = 0, .end = 10};
    TEST_CHECK(found_starts(&layers, all, BK_PAINT_BACK) == 80263);
    TEST_CHECK(found_starts(&layers, (bk_mark_range){.start = 1, .end = 3}, BK_PAINT_BACK) == 23);
    TEST_CHECK(found_starts(&layers, (bk_mark_range){.start = 9, .end = 9}, BK_PAINT_BACK) == 86);
    TEST_CHECK(found_starts(&layers, all, BK_PAINT_RULER) == 0);
    layers_close();
}

static void one_after_another(void) {
    layers_open();
    const bk_mark_range all = {.start = 0, .end = 10};
    const bk_layers layers = {.decorations = &decorations,
        .layers = {{.marks = &marks,
                       .left_out = 1,
                       .look = {.look = 2, .paint = BK_PAINT_BACK | BK_PAINT_RULER}},
            {.range = {.start = 3, .end = 5}, .look = {.look = 3, .paint = BK_PAINT_BACK}},
            {.range = {.start = 4, .end = 4}, .look = {.look = 4}}},
        .count = 3};
    TEST_CHECK(found_starts(&layers, all, BK_PAINT_BACK) == 8063);
    TEST_CHECK(found_starts(&layers, all, BK_PAINT_RULER) == 6);
    TEST_CHECK(found_starts(&layers, all, BK_PAINT_GLYPH) == 0);
    // Also the ones that only touch it with an end.
    TEST_CHECK(found_starts(&layers, (bk_mark_range){.start = 5, .end = 6}, BK_PAINT_ALL) == 63);
    TEST_CHECK(found_starts(&layers, (bk_mark_range){.start = 6, .end = 7}, BK_PAINT_ALL) == 6);
    layers_close();
}

static void without_decorations(void) {
    layers_open();
    const bk_layers layers = {
        .layers = {{.marks = &marks, .left_out = BK_LAYERS_NO_MARK, .look = {.paint = 1}}},
        .count = 1};
    TEST_CHECK(found_starts(&layers, (bk_mark_range){.start = 3, .end = 10}, BK_PAINT_ALL) == 36);
    const bk_layers none = {.count = 0};
    TEST_CHECK(found_starts(&none, (bk_mark_range){.start = 0, .end = 10}, BK_PAINT_ALL) == 0);
    layers_close();
}

// The filter of the view is also for the layers.
static void some_are_left_out(void) {
    layers_open();
    const bk_mark_range all = {.start = 0, .end = 10};
    const bk_mark_range range = {.start = 7, .end = 7};
    bk_layers layers = {
        .layers = {{.range = range,
            .look = {.owner = 2, .paint = BK_PAINT_BACK, .flags = BK_DECORATION_IS_FONT}}},
        .count = 1};
    TEST_CHECK(found_starts(&layers, all, BK_PAINT_ALL) == 7);
    layers.filter.owner = 2;
    TEST_CHECK(found_starts(&layers, all, BK_PAINT_ALL) == 7);
    layers.filter.owner = 3;
    TEST_CHECK(found_starts(&layers, all, BK_PAINT_ALL) == 0);
    layers.layers[0].look.owner = 0;
    TEST_CHECK(found_starts(&layers, all, BK_PAINT_ALL) == 7);
    layers.filter.without = BK_DECORATION_IS_FONT;
    TEST_CHECK(found_starts(&layers, all, BK_PAINT_ALL) == 0);
    layers_close();
}

static uint32_t found_lines(const bk_layers *layers, bk_mark_range range, bk_mark_range lines) {
    bk_layers_walk walk = bk_layers_search(range, lines, BK_PAINT_BACK);
    bk_layers_found found;
    uint32_t starts = 0;
    while (bk_layers_next(layers, &walk, &found)) starts = (10U * starts) + found.range.start;
    return starts;
}

// The ones that take whole lines are looked for in all of the line, and the others in the range.
static void whole_lines(void) {
    layers_open();
    bk_layers layers = {.decorations = &decorations,
        .layers = {{.marks = &marks,
            .left_out = BK_LAYERS_NO_MARK,
            .look = {.paint = BK_PAINT_BACK}}},
        .count = 1};
    static const uint32_t starts[] = {1, 6};
    for (uint32_t index = 0; index < 2; index += 1) {
        const bk_decoration_options whole = {
            .range = {.start = starts[index], .end = starts[index]},
            .decoration = {.paint = BK_PAINT_BACK, .flags = BK_DECORATION_WHOLE_LINE}};
        bk_mark added;
        TEST_CHECK(bk_decorations_add(&decorations, &whole, &added) == BK_OK);
    }
    const bk_mark_range range = {.start = 5, .end = 6};
    const bk_mark_range line = {.start = 0, .end = 10};
    TEST_CHECK(found_lines(&layers, range, range) == 636);
    TEST_CHECK(found_lines(&layers, range, line) == 1636);
    TEST_CHECK(found_lines(&layers, (bk_mark_range){.start = 8, .end = 8}, line) == 8166);
    layers.layers[0].look.flags = BK_DECORATION_WHOLE_LINE;
    TEST_CHECK(found_lines(&layers, range, line) == 16036);
    layers.filter.without = BK_DECORATION_WHOLE_LINE;
    TEST_CHECK(found_lines(&layers, range, line) == 0);
    layers_close();
}

int main(void) {
    static const test_case cases[] = {
        TEST_CASE(ranges_without_marks),
        TEST_CASE(one_after_another),
        TEST_CASE(without_decorations),
        TEST_CASE(some_are_left_out),
        TEST_CASE(whole_lines),
    };
    return test_run(cases, sizeof(cases) / sizeof(cases[0]));
}

#include "view/sticky.h"

#include "base/arena.h"
#include "base/result.h"
#include "base/units.h"
#include "language/fold_ranges.h"
#include "test.h"
#include "text/app.h"
#include "text/document.h"
#include "text/marks.h"
#include "view/heights.h"
#include "view/line_walk.h"
#include "view/projection.h"
#include "view/spans.h"
#include "view/vertical.h"

#include <stdalign.h>
#include <stdbool.h>
#include <stdint.h>
#include <string.h>

#define NARROW 16U
#define ROW 10U
#define FOLDS_MAX 64U
#define LINES 40U

static alignas(BK_ARENA_ALIGNMENT_BYTES_MAX) uint8_t memory_of_view[1U << 20U];
static app_memory memory;
static bk_document *document;
static bk_projection projection;
static bk_fold_list folds;

static void view_open(const char *text, uint32_t columns) {
    memory = (app_memory){.allocations = 0};
    document = app_document(&memory, text, 65536);
    bk_arena arena = bk_arena_open(memory_of_view, sizeof(memory_of_view));
    const bk_projection_limits limits = {
        .spans_max = 1024, .zones_max = 8, .tall_max = 4, .hints_max = 4, .hint_text_max = 256};
    projection = bk_projection_create(&arena, &limits);
    folds = bk_fold_list_create(&arena, FOLDS_MAX);
    const bk_line_rules rules = {
        .widths = {.narrow = NARROW, .wide = 2U * NARROW, .control = NARROW, .tab_size = 4},
        .row_width = (uint64_t)columns * NARROW};
    TEST_CHECK(bk_projection_attach(&projection, document, &rules) == BK_OK);
    bk_vertical_row_height_set(&projection, ROW);
}

static void view_close(void) {
    bk_projection_detach(&projection);
    TEST_CHECK(bk_document_destroy(document) == BK_OK);
}

// Lines from one, as in the tests of Monaco, and the last one of a symbol is not in it.
static void symbol_add(uint32_t first, uint32_t end) {
    const bk_fold_range fold = {.start_line = first - 1U, .end_line = end - 2U};
    bk_fold_list_add(&folds, &fold);
}

static void lines_are(uint64_t top, const char *expected) {
    bk_sticky_line lines[BK_STICKY_MAX];
    TEST_CHECK(bk_fold_list_nest(&folds));
    const uint32_t count = bk_sticky_find(&projection, &folds, top, 5, lines);
    TEST_CHECK(count == strlen(expected));
    for (uint32_t index = 0; index < count; index += 1) {
        TEST_CHECK(lines[index].line + 1U == (uint32_t)expected[index] - (uint32_t)'0');
    }
}

static const char monaco_text[] = "function foo() {\n\n}\n/* comment related to TestClass\n end of "
                                  "the comment */\n@classDecorator\n"
                                  "class TestClass {\n// comment related to a "
                                  "function\nfunctionOfClass(){\nfunction function1(){\n"
                                  "}\n}}\nfunction bar() { function insideBar() {}\n}";

static void symbols_of_monaco(void) {
    symbol_add(1, 3);
    symbol_add(7, 12);
    symbol_add(9, 12);
    // `function1` goes from a line to the next one, and `bar` too: they are never at the top.
}

// Issue 157180 of `stickyScroll.test.ts`.
static void the_scope_of_a_line(void) {
    view_open(monaco_text, 80);
    symbols_of_monaco();
    lines_are(0, "");
    lines_are(1, "1");
    lines_are(ROW + 1U, "1");
    lines_are((4U * ROW) + 1U, "");
    lines_are((8U * ROW) + 1U, "79");
    lines_are((9U * ROW) + 1U, "79");
    lines_are((10U * ROW) + 1U, "7");
    view_close();
}

// Issue 156268.
static void inside_of_a_fold(void) {
    view_open(monaco_text, 80);
    symbols_of_monaco();
    TEST_CHECK(bk_projection_hide(&projection, (bk_line){1}, 1, BK_HIDDEN_BY_APP) == BK_OK);
    TEST_CHECK(bk_projection_hide(&projection, (bk_line){9}, 2, BK_HIDDEN_BY_APP) == BK_OK);
    lines_are(1, "1");
    lines_are(ROW + 1U, "");
    lines_are((6U * ROW) + 1U, "79");
    lines_are((7U * ROW) + 1U, "7");
    lines_are((10U * ROW) + 1U, "");
    view_close();
}

// Issue 159271. Two that start in the same line are one here, as in the folds.
static void one_starts_with_another(void) {
    view_open("class TestClass { foo() {\nfunction bar(){\n\n}}\n}\n", 80);
    symbol_add(1, 5);
    symbol_add(2, 4);
    lines_are(1, "12");
    lines_are(ROW + 1U, "12");
    lines_are((2U * ROW) + 1U, "1");
    lines_are((3U * ROW) + 1U, "1");
    lines_are((4U * ROW) + 1U, "");
    view_close();
}

// `getLineHeightForPosition` of where a line starts.
static uint32_t model_height(uint32_t line) {
    const uint32_t seen = bk_projection_line_seen(&projection, line, true);
    for (uint32_t row = 0; row < bk_projection_rows(&projection); row += 1) {
        if (bk_projection_row(&projection, row).line != seen) continue;
        return bk_vertical_row(&projection, row).height;
    }
    return ROW;
}

// What Monaco does: it looks at every one, with its place by the height of the ones around it.
static uint32_t model_find(uint64_t top, uint32_t count_max, bk_sticky_line *lines) {
    uint32_t count = 0;
    for (uint32_t index = 0; index < folds.count && count < count_max; index += 1) {
        const bk_fold_range fold = bk_fold_list_at(&folds, index);
        uint32_t used = 0;
        for (uint32_t up = bk_fold_list_parent(&folds, index); up != BK_FOLD_NONE;
            up = bk_fold_list_parent(&folds, up)) {
            used += model_height(bk_fold_list_at(&folds, up).start_line);
        }
        const bool is_seen = bk_projection_is_seen(&projection, (bk_line){fold.start_line});
        const uint32_t next = bk_projection_line_seen(&projection, fold.start_line, false);
        if (!is_seen && fold.end_line <= next) continue;
        // The place of a hidden line is the one of the line that is seen before it.
        const uint32_t start = bk_projection_line_seen(&projection, fold.start_line, true);
        const uint32_t end = bk_projection_line_seen(&projection, fold.end_line, true);
        uint64_t start_top = UINT64_MAX;
        uint64_t bottom = 0;
        for (uint32_t row = 0; row < bk_projection_rows(&projection); row += 1) {
            const uint32_t line = bk_projection_row(&projection, row).line;
            const bk_box box = bk_vertical_row(&projection, row);
            if (line == start && start_top == UINT64_MAX) start_top = box.top;
            if (line == end) bottom = box.top + box.height;
        }
        const uint64_t place = top + used;
        if (place <= start_top || place > bottom) continue;
        const uint32_t own = model_height(fold.start_line);
        const uint64_t up = place + own > bottom ? place + own - bottom : 0;
        lines[count] = (bk_sticky_line){.line = fold.start_line,
            .end_line = fold.end_line,
            .top = (int32_t)used - (int32_t)up,
            .height = own};
        count += 1;
    }
    return count;
}

static bool ends_one(uint32_t line) {
    for (uint32_t index = 0; index < folds.count; index += 1) {
        if (bk_fold_list_at(&folds, index).end_line == line) return true;
    }
    return false;
}

// None starts where another one ends: Monaco shows both of them there, and here only the last one.
static void random_folds(test_random *random) {
    uint32_t ends[FOLDS_MAX];
    uint32_t depth = 0;
    for (uint32_t line = 0; line + 2U < LINES && folds.count < FOLDS_MAX; line += 1) {
        while (depth > 0 && ends[depth - 1U] <= line) depth -= 1;
        if (test_random_next(random) % 2U == 0 || ends_one(line)) continue;
        const uint32_t most = depth == 0 ? LINES - 1U : ends[depth - 1U];
        const uint32_t end = line + 1U + (test_random_next(random) % (most - line));
        bk_fold_list_add(&folds, &(bk_fold_range){.start_line = line, .end_line = end});
        ends[depth] = end;
        depth += 1;
    }
}

static void random_places(void) {
    test_random random = {.state = 3};
    uint32_t found = 0;
    for (uint32_t round = 0; round < 60U; round += 1) {
        char text[LINES * 50U] = "";
        for (uint32_t line = 0; line < LINES; line += 1) {
            const char *own = test_random_next(&random) % 5U == 0
                                  ? "some words that take more than one row of it"
                                  : "a";
            test_text_add(text, sizeof(text), own);
            if (line + 1U < LINES) test_text_add(text, sizeof(text), "\n");
        }
        view_open(text, 20);
        random_folds(&random);
        TEST_CHECK(bk_fold_list_nest(&folds));
        for (uint32_t index = 0; index < 3U; index += 1) {
            // Only a fold hides lines.
            const bk_fold_range fold = bk_fold_list_at(
                &folds, test_random_next(&random) % folds.count);
            TEST_CHECK(bk_projection_hide(&projection, (bk_line){fold.start_line + 1U},
                           fold.end_line - fold.start_line, BK_HIDDEN_BY_APP) == BK_OK);
            bk_mark mark;
            const bk_zone_options zone = {.place = test_random_next(&random) % 40U, .height = 25};
            TEST_CHECK(bk_vertical_zone_add(&projection, &zone, &mark) == BK_OK);
            if (round % 4U == 0) continue; // Some have no row with a height of its own.
            const uint32_t start = test_random_next(&random) % 40U;
            const bk_mark_range range = {
                .start = start, .end = start + (test_random_next(&random) % 20U)};
            const uint32_t parts = BK_ROW_PARTS * (1U + (test_random_next(&random) % 10U)) / 4U;
            TEST_CHECK(bk_vertical_tall_add(&projection, range, parts, &mark) == BK_OK);
        }
        const uint64_t height = bk_vertical_height(&projection);
        for (uint64_t top = 0; top < height; top += 1U + (test_random_next(&random) % 7U)) {
            const uint32_t count_max = 1U + (test_random_next(&random) % 6U);
            bk_sticky_line lines[BK_STICKY_MAX];
            bk_sticky_line expected[BK_STICKY_MAX];
            const uint32_t count = bk_sticky_find(&projection, &folds, top, count_max, lines);
            TEST_CHECK(count == model_find(top, count_max, expected));
            for (uint32_t index = 0; index < count; index += 1) {
                TEST_CHECK(lines[index].line == expected[index].line);
                TEST_CHECK(lines[index].end_line == expected[index].end_line);
                TEST_CHECK(lines[index].top == expected[index].top);
                TEST_CHECK(lines[index].height == expected[index].height);
            }
            found += count;
        }
        view_close();
    }
    TEST_CHECK(found > 5000U);
}

static void how_many(void) {
    TEST_CHECK(bk_sticky_max(5, 1000, 19) == 5);
    TEST_CHECK(bk_sticky_max(5, 190, 19) == 3); // 2.5 is three, as `Math.round`.
    TEST_CHECK(bk_sticky_max(5, 180, 19) == 2);
    TEST_CHECK(bk_sticky_max(100, 65000, 10) == BK_STICKY_MAX);
    TEST_CHECK(bk_sticky_max(5, 0, 19) == 0);
}

int main(void) {
    static const test_case cases[] = {
        TEST_CASE(the_scope_of_a_line),
        TEST_CASE(inside_of_a_fold),
        TEST_CASE(one_starts_with_another),
        TEST_CASE(random_places),
        TEST_CASE(how_many),
    };
    return test_run(cases, sizeof(cases) / sizeof(cases[0]));
}

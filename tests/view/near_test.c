// The text close to the screen, against a slow model that looks at the rows and lines one by one.
#include "view/near.h"

#include "base/arena.h"
#include "base/result.h"
#include "base/units.h"
#include "blinky.h"
#include "test.h"
#include "text/app.h"
#include "text/document.h"
#include "view/line_walk.h"
#include "view/projection.h"
#include "view/scroll.h"
#include "view/spans.h"
#include "view/vertical.h"

#include <stdalign.h>
#include <stdbool.h>
#include <stddef.h>
#include <stdint.h>
#include <string.h>

#define NARROW 16U
#define ROW 10U
#define LINES 200U
#define RANGES_MAX 64U

static alignas(BK_ARENA_ALIGNMENT_BYTES_MAX) uint8_t memory_of_view[1U << 20U];
static app_memory memory;
static bk_document *document;
static bk_projection projection;
static bk_scroll scroll;

// Each line has one letter, so the line `n` from zero goes from `2 * n` to `2 * n + 1`.
static void view_open(uint32_t rows) {
    char text[LINES * 2U];
    memset(text, 'x', sizeof(text));
    for (uint32_t at = 1; at < sizeof(text); at += 2U) text[at] = '\n';
    text[sizeof(text) - 1U] = '\0';
    memory = (app_memory){.allocations = 0};
    document = app_document(&memory, text, 65536);
    bk_arena arena = bk_arena_open(memory_of_view, sizeof(memory_of_view));
    const bk_projection_limits limits = {
        .spans_max = 1024, .zones_max = 8, .tall_max = 4, .hints_max = 4, .hint_text_max = 256};
    projection = bk_projection_create(&arena, &limits);
    const bk_line_rules rules = {
        .widths = {.narrow = NARROW, .wide = 2U * NARROW, .control = NARROW, .tab_size = 4}};
    TEST_CHECK(bk_projection_attach(&projection, document, &rules) == BK_OK);
    bk_vertical_row_height_set(&projection, ROW);
    scroll = bk_scroll_create(&arena);
    const bk_scroll_options options = {.width = 1000, .height = rows * ROW};
    TEST_CHECK(bk_scroll_attach(&scroll, &projection, &options) == BK_OK);
}

static void view_close(void) {
    bk_scroll_detach(&scroll);
    bk_projection_detach(&projection);
    TEST_CHECK(bk_document_destroy(document) == BK_OK);
}

static void near_is(uint32_t more, const uint32_t (*expected)[2], uint32_t count) {
    blk_range ranges[RANGES_MAX];
    TEST_CHECK(bk_near_ranges(&scroll, &projection, more, ranges, RANGES_MAX) == count);
    for (uint32_t index = 0; index < count; index += 1) {
        TEST_CHECK(ranges[index].start == UINT64_C(2) * expected[index][0]);
        TEST_CHECK(ranges[index].end == (UINT64_C(2) * expected[index][1]) + 1U);
    }
}

static void a_screen_to_each_side(void) {
    view_open(30);
    bk_scroll_top_set(&scroll, UINT64_C(80) * ROW);
    near_is(0, (const uint32_t[][2]){{50, 139}}, 1);
    near_is(5, (const uint32_t[][2]){{45, 144}}, 1);
    near_is(1000, (const uint32_t[][2]){{0, LINES - 1U}}, 1);
    bk_scroll_top_set(&scroll, 0);
    near_is(0, (const uint32_t[][2]){{0, 59}}, 1);
    TEST_CHECK(bk_near_ranges(&scroll, &projection, 0, NULL, 0) == 1);
    view_close();
}

static void a_small_screen(void) {
    view_open(3);
    bk_scroll_top_set(&scroll, UINT64_C(80) * ROW);
    near_is(0, (const uint32_t[][2]){{60, 102}}, 1);
    view_close();
}

static void hidden_lines(void) {
    view_open(30);
    bk_scroll_top_set(&scroll, UINT64_C(80) * ROW);
    TEST_CHECK(bk_projection_hide(&projection, (bk_line){90}, 10, BK_HIDDEN_BY_APP) == BK_OK);
    near_is(0, (const uint32_t[][2]){{50, 89}, {100, 149}}, 2);
    near_is(4, (const uint32_t[][2]){{46, 93}, {96, 153}}, 2);
    near_is(5, (const uint32_t[][2]){{45, 94}, {95, 154}}, 2);
    near_is(6, (const uint32_t[][2]){{44, 155}}, 1); // Both have the lines 94 and 95.
    blk_range one;
    TEST_CHECK(bk_near_ranges(&scroll, &projection, 0, &one, 1) == 2);
    TEST_CHECK(one.start == 100);
    view_close();
}

static void range_expand(bool *is_near, uint32_t line, uint32_t more) {
    const uint32_t first = line < more ? 0 : line - more;
    for (uint32_t each = first; each < LINES && each <= line + more; each += 1) {
        is_near[each] = true;
    }
}

static void model_check(uint32_t rows, uint32_t more) {
    const bk_scroll_window window = bk_scroll_window_get(&scroll);
    const uint32_t around = rows < 20U ? 20U : rows;
    const uint32_t all = bk_projection_rows(&projection);
    bool is_near[LINES] = {false};
    for (uint32_t row = 0; row < all; row += 1) {
        if (row + around < window.first_whole || row > window.last_whole + around) continue;
        range_expand(is_near, bk_projection_row(&projection, row).line, more);
    }
    blk_range ranges[RANGES_MAX];
    const uint32_t count = bk_near_ranges(&scroll, &projection, more, ranges, RANGES_MAX);
    TEST_CHECK(count > 0 && count <= RANGES_MAX);
    bool is_said[LINES] = {false};
    for (uint32_t index = 0; index < count; index += 1) {
        TEST_CHECK(index == 0 || ranges[index - 1U].end < ranges[index].start);
        for (uint64_t line = ranges[index].start / 2U; line <= ranges[index].end / 2U; line += 1) {
            is_said[line] = true;
        }
    }
    TEST_CHECK(memcmp(is_near, is_said, sizeof(is_near)) == 0);
}

static void by_chance(void) {
    test_random random = {.state = 20261223};
    for (uint32_t round = 0; round < 300; round += 1) {
        const uint32_t rows = 1U + (uint32_t)(test_random_next(&random) % 40U);
        view_open(rows);
        for (uint32_t step = 0; step < 6; step += 1) {
            const uint32_t line = (uint32_t)(test_random_next(&random) % LINES);
            const uint32_t lines = 1U + (uint32_t)(test_random_next(&random) % 9U);
            if (line + lines > LINES) continue;
            const bk_result hidden = bk_projection_hide(
                &projection, (bk_line){line}, lines, BK_HIDDEN_BY_APP);
            TEST_CHECK(hidden == BK_OK);
        }
        bk_scroll_top_set(&scroll, test_random_next(&random) % (LINES * (uint64_t)ROW));
        model_check(rows, (uint32_t)(test_random_next(&random) % 12U));
        view_close();
    }
}

int main(void) {
    static const test_case cases[] = {
        TEST_CASE(a_screen_to_each_side),
        TEST_CASE(a_small_screen),
        TEST_CASE(hidden_lines),
        TEST_CASE(by_chance),
    };
    return test_run(cases, sizeof(cases) / sizeof(cases[0]));
}

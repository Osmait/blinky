// The guides of the rows of a view. `guides_replay` compares them with Monaco, and here is what it
// does not say: the room that ends, and the rows of the end.
#include "base/memory.h"
#include "view/row_guides.h"

#include "base/arena.h"
#include "base/result.h"
#include "base/units.h"
#include "blinky.h"
#include "language/folds_world.h"
#include "language/heads.h"
#include "test.h"
#include "view/line_walk.h"
#include "view/projection.h"
#include "view/row_order.h"
#include "view/spans.h"

#include <stdalign.h>
#include <stdbool.h>
#include <stdint.h>

#define GUIDES_MAX 64U
#define ROWS_MAX 16U
#define TEXT_MAX 256U
#define NARROW 8U

static alignas(BK_ARENA_ALIGNMENT_BYTES_MAX) uint8_t memory_of_view[1U << 20U];
static folds_world world;
static bk_projection projection;
static bk_row_guide found[GUIDES_MAX];
static bk_row_order *order_now; // Or NULL.

static void view_open(const char *text, uint32_t columns) {
    const folds_world_options options = {
        .lines_max = 4096, .limit = 40, .kept_max = 20, .language = HEADS_PLAIN};
    folds_world_open(&world, text, &options);
    bk_arena arena = bk_arena_open(memory_of_view, sizeof(memory_of_view));
    const bk_projection_limits limits = {
        .spans_max = 256, .zones_max = 4, .tall_max = 4, .hints_max = 4, .hint_text_max = 256};
    const bk_line_rules rules = {
        .widths = {.narrow = NARROW, .wide = 16, .control = NARROW, .tab_size = 4},
        .row_width = (uint64_t)columns * NARROW};
    projection = bk_projection_create(&arena, &limits);
    TEST_CHECK(bk_projection_attach(&projection, world.document, &rules) == BK_OK);
}

static void view_close(void) {
    bk_projection_detach(&projection);
    folds_world_close(&world);
    bk_arena arena = bk_arena_open(memory_of_view, sizeof(memory_of_view));
    bk_memory_allow(arena.memory, arena.size_bytes);
}

static bk_row_guides guides_of(uint32_t row_first, uint32_t rows_count, uint32_t max) {
    static uint16_t levels[ROWS_MAX];
    static uint8_t text[TEXT_MAX];
    bk_row_guides_room room = {
        .levels = levels, .levels_max = ROWS_MAX, .text = text, .text_bytes_max = sizeof(text)};
    const bk_row_guides_source source = {.projection = &projection,
        .indents = &world.indents,
        .indent_size = 4,
        .row_first = row_first,
        .rows_count = rows_count,
        .units_narrow = NARROW,
        .width_max = UINT64_C(20) * NARROW,
        .highlights_indent = true,
        .order = order_now};
    bk_row_guides guides = {.guides = found, .max = max};
    bk_row_guides_find(&source, &room, &guides);
    TEST_CHECK(!guides.is_rough);
    return guides;
}

static bool guide_is(uint32_t at, uint32_t row, uint32_t level, uint32_t is_active) {
    const bk_row_guide *one = &found[at];
    return one->row == row && one->level == level && one->is_active == is_active &&
           one->kind == BLK_GUIDE_INDENT && one->x == UINT64_C(4) * NARROW * level &&
           one->width == NARROW;
}

static void of_the_indentation(void) {
    view_open("a\n    b\n        c\n\nd", 100);
    folds_world_settle(&world);
    bk_row_guides guides = guides_of(0, 5, GUIDES_MAX);
    TEST_CHECK(guides.count == 4 && !guides.has_more && !guides.is_guess);
    TEST_CHECK(guide_is(0, 1, 0, 1) && guide_is(1, 2, 0, 1) && guide_is(2, 2, 1, 0));
    TEST_CHECK(guide_is(3, 3, 0, 1));
    // The hidden lines have none, and the others are the same ones.
    TEST_CHECK(bk_projection_hide(&projection, (bk_line){1}, 1, BK_HIDDEN_BY_APP) == BK_OK);
    guides = guides_of(0, 4, GUIDES_MAX);
    TEST_CHECK(guides.count == 3 && guide_is(0, 1, 0, 1));
    view_close();
}

static void a_line_that_wraps(void) {
    view_open("a a a a a a a a a a a a a a a a\n    b", 6);
    folds_world_settle(&world);
    // Nobody measured the first line, which has more than one row.
    const bk_row_guides guides = guides_of(0, ROWS_MAX, GUIDES_MAX);
    const uint32_t rows = bk_projection_rows(&projection);
    TEST_CHECK(rows > 4 && guides.count >= 1);
    TEST_CHECK(found[guides.count - 1U].row == rows - 1U);
    // Past the end is the last row.
    TEST_CHECK(guides_of(1000, 3, GUIDES_MAX).count == 1);
    TEST_CHECK(found[0].row == rows - 1U);
    view_close();
}

static void what_does_not_fit(void) {
    view_open("a\n    b\n        c\n            d", 100);
    folds_world_settle(&world);
    bk_row_guides guides = guides_of(0, 4, 2);
    TEST_CHECK(guides.count == 2 && guides.has_more);
    guides = guides_of(0, 4, 6);
    TEST_CHECK(guides.count == 6 && !guides.has_more);
    view_close();
}

// The columns of a line from right to left are counted from its right side.
static void of_a_line_from_right_to_left(void) {
    static alignas(BK_ARENA_ALIGNMENT_BYTES_MAX) uint8_t memory_of_order[32768];
    view_open("a\n    b\n        c", 100);
    folds_world_settle(&world);
    bk_arena arena = bk_arena_open(memory_of_order, sizeof(memory_of_order));
    bk_row_order order = bk_row_order_create(&arena, TEXT_MAX);
    bk_row_order_rules rules = {
        .direction = BK_ROW_FROM_RIGHT, .row_bytes_max = TEXT_MAX, .width = 100};
    bk_row_order_start(&order, &projection, &rules);
    order_now = &order;
    TEST_CHECK(guides_of(0, 3, GUIDES_MAX).count == 3);
    TEST_CHECK(found[0].row == 1 && found[0].level == 0 && found[0].x == 100);
    TEST_CHECK(found[1].row == 2 && found[1].level == 0 && found[1].x == 100);
    TEST_CHECK(found[2].row == 2 && found[2].level == 1 && found[2].x == 68);
    // The first one is too far to the right, and the second one is not.
    rules.width = 180;
    bk_row_order_start(&order, &projection, &rules);
    TEST_CHECK(guides_of(2, 1, GUIDES_MAX).count == 1);
    TEST_CHECK(found[0].level == 1 && found[0].x == 148);
    order_now = NULL;
    view_close();
}

int main(void) {
    static const test_case cases[] = {
        TEST_CASE(of_the_indentation),
        TEST_CASE(a_line_that_wraps),
        TEST_CASE(what_does_not_fit),
        TEST_CASE(of_a_line_from_right_to_left),
    };
    return test_run(cases, sizeof(cases) / sizeof(cases[0]));
}

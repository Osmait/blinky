// Where the letters of a row in two directions are on the screen.
#include "view/row_order.h"

#include "base/arena.h"
#include "base/result.h"
#include "language/given_tokens.h"
#include "test.h"
#include "text/app.h"
#include "text/document.h"
#include "text/marks.h"
#include "view/decorations.h"
#include "view/line_walk.h"
#include "view/projection.h"
#include "view/row_order_model.h"

#include <stdalign.h>
#include <stdbool.h>
#include <stdint.h>

#define NARROW 10U
#define ROOM 256U
#define ROUNDS 1000U

static alignas(BK_ARENA_ALIGNMENT_BYTES_MAX) uint8_t memory_of_view[1U << 20U];

static void random_part(uint64_t seed) {
    test_random random = {.state = seed};
    static uint8_t actions[400];
    row_order_counts counts = {.rows = 0};
    for (uint32_t round = 0; round < ROUNDS; round += 1) {
        const uint32_t most = round % 10U == 0 ? 400U : 60U;
        const uint32_t count = 12U + (test_random_next(&random) % (most - 12U));
        for (uint32_t at = 0; at < count; at += 1) {
            actions[at] = (uint8_t)test_random_next(&random);
        }
        row_order_model_run(actions, count, &counts);
    }
    TEST_CHECK(counts.rows > 2500);
    TEST_CHECK(counts.ordered > 1200);
    TEST_CHECK(counts.from_right > 500 && counts.from_right < counts.ordered);
    TEST_CHECK(counts.in_parts > 25);
}

// Four parts, which run at the same time.
static void random_rows_equal_the_model(void) {
    random_part(97);
}

static void random_rows_equal_the_model_1(void) {
    random_part(98);
}

static void random_rows_equal_the_model_2(void) {
    random_part(99);
}

static void random_rows_equal_the_model_3(void) {
    random_part(100);
}

typedef struct world {
    app_memory memory;
    bk_document *document;
    bk_line_rules rules;
    bk_projection projection;
    bk_given given;
    bk_row_order order;
    bk_row_order_rules how;
} world;

static world here;

static void world_open(const char *text, bk_row_direction direction) {
    here = (world){
        .rules = {
            .widths = {.narrow = NARROW, .wide = 2U * NARROW, .control = NARROW, .tab_size = 4}}};
    here.document = app_document(&here.memory, text, 65536);
    bk_arena arena = bk_arena_open(memory_of_view, sizeof(memory_of_view));
    const bk_projection_limits limits = {.spans_max = 64,
        .zones_max = 1,
        .tall_max = 1,
        .hints_max = 4,
        .hint_text_max = 64,
        .long_lines = {.parts_max = 8,
            .part_bytes = 1024,
            .line_bytes = 4096,
            .exact_bytes = 1U << 20U,
            .step_rows = 8}};
    here.projection = bk_projection_create(&arena, &limits);
    here.given = bk_given_create(&arena, 64, false);
    here.order = bk_row_order_create(&arena, ROOM);
    TEST_CHECK(bk_projection_attach(&here.projection, here.document, &here.rules) == BK_OK);
    TEST_CHECK(bk_given_attach(&here.given, here.document) == BK_OK);
    here.how = (bk_row_order_rules){
        .given = {&here.given}, .direction = direction, .row_bytes_max = ROOM, .width = 200};
    bk_row_order_start(&here.order, &here.projection, &here.how);
}

static void world_close(void) {
    bk_given_detach(&here.given);
    bk_projection_detach(&here.projection);
    TEST_CHECK(bk_document_destroy(here.document) == BK_OK);
}

static bool row_open(uint32_t number) {
    const bk_view_row row = bk_projection_row(&here.projection, number);
    bool is_rough = false;
    const bool is_ordered = bk_row_order_open(&here.order, &row, &is_rough);
    TEST_CHECK(!is_rough);
    return is_ordered;
}

static uint64_t x_of(uint32_t at) {
    bool is_rough = false;
    return bk_row_order_x(&here.order, at, &is_rough);
}

// `ab ` and three letters of Hebrew, and then `cd`: the ones in the middle go the other way.
static void a_word_in_the_middle(void) {
    world_open("ab \xd7\x90\xd7\x91\xd7\x92 cd\nplain", BK_ROW_FROM_LEFT);
    TEST_CHECK(row_open(0));
    TEST_CHECK(!bk_row_order_is_from_right(&here.order));
    TEST_CHECK(here.order.runs_count == 3);
    TEST_CHECK(x_of(0) == 0);
    // Before the first one there are two places, and the one at the left is the end of the blank.
    TEST_CHECK(x_of(3) == 30);
    TEST_CHECK(x_of(5) == 50);
    TEST_CHECK(x_of(7) == 40);
    TEST_CHECK(x_of(9) == 30);
    TEST_CHECK(x_of(10) == 70);
    bool is_rough = false;
    // The first letter of the screen is the last one of the text.
    TEST_CHECK(bk_row_order_at(&here.order, 32, &is_rough).at == 9);
    TEST_CHECK(bk_row_order_at(&here.order, 58, &is_rough).at == 3);
    TEST_CHECK(bk_row_order_at(&here.order, 62, &is_rough).at == 9);
    // A blank and the first letter of the word are two boxes.
    bk_row_order_boxes walk = bk_row_order_boxes_of(&here.order, 2, 5, &is_rough);
    bk_row_order_box box;
    TEST_CHECK(bk_row_order_boxes_next(&here.order, &walk, &box));
    TEST_CHECK(box.left == 20 && box.right == 30);
    TEST_CHECK(bk_row_order_boxes_next(&here.order, &walk, &box));
    TEST_CHECK(box.left == 50 && box.right == 60);
    TEST_CHECK(!bk_row_order_boxes_next(&here.order, &walk, &box));
    TEST_CHECK(!row_open(1));
    const bk_view_row plain = bk_projection_row(&here.projection, 1);
    TEST_CHECK(bk_row_order_is_plain(&here.order, &plain, (const uint8_t *)"plain"));
    world_close();
}

// Two texts of one letter in a list keep their order if each one is a token, and are turned around
// if nobody says it.
static void each_token_is_apart(void) {
    world_open("[\"\xd7\x90\", \"\xd7\x91\"]", BK_ROW_FROM_LEFT);
    TEST_CHECK(row_open(0));
    bool is_rough = false;
    TEST_CHECK(bk_row_order_at(&here.order, 22, &is_rough).at == 10);
    const bk_given_token tokens[] = {{1, 5, 1}, {7, 11, 2}};
    const bk_given_answer answer = {
        .version = here.document->version, .range = {.end = 12}, .tokens = tokens, .count = 2};
    uint32_t left_out = 0;
    TEST_CHECK(bk_given_set(&here.given, &answer, &left_out) == BK_OK);
    bk_row_order_start(&here.order, &here.projection, &here.how);
    TEST_CHECK(row_open(0));
    TEST_CHECK(x_of(1) == 10 && x_of(7) == 60 && x_of(11) == 90);
    world_close();
}

static void a_line_from_right_to_left(void) {
    world_open("ab\n\nabcdefghijklmnopqrstuvwxyz", BK_ROW_FROM_RIGHT);
    TEST_CHECK(row_open(0));
    TEST_CHECK(bk_row_order_is_from_right(&here.order));
    TEST_CHECK(here.order.left == 180 && here.order.right == 200);
    TEST_CHECK(x_of(0) == 180);
    bool is_rough = false;
    const bk_row_order_hit after = bk_row_order_at(&here.order, 100, &is_rough);
    TEST_CHECK(after.at == 2 && after.is_past && after.width == 100);
    // One without letters is at the right too.
    TEST_CHECK(row_open(1));
    TEST_CHECK(x_of(0) == 200);
    // This one has no room, and starts at the left.
    TEST_CHECK(row_open(2));
    TEST_CHECK(here.order.left == 0 && here.order.right == 260);
    world_close();
}

static void the_text_says_its_direction(void) {
    world_open("1. \xd7\x90 a\n1. a \xd7\x90\n...", BK_ROW_BY_TEXT);
    TEST_CHECK(row_open(0));
    TEST_CHECK(bk_row_order_is_from_right(&here.order));
    const uint64_t number = bk_row_order_number(&here.order);
    TEST_CHECK(row_open(1));
    TEST_CHECK(!bk_row_order_is_from_right(&here.order));
    TEST_CHECK(bk_row_order_number(&here.order) != number);
    TEST_CHECK(!row_open(2));
    world_close();
}

static bool line_is_from_right(uint32_t line) {
    bk_row_order_start(&here.order, &here.projection, &here.how);
    (void)bk_projection_row(&here.projection, line);
    return bk_row_order_line_is_from_right(&here.order);
}

// The direction of a line is kept for its other cursors, until something that it depends on
// changes.
static void a_direction_stays_while_nothing_changes(void) {
    world_open("a \xd7\x90\n\xd7\x90 a", BK_ROW_BY_TEXT);
    TEST_CHECK(!line_is_from_right(0) && !line_is_from_right(0));
    TEST_CHECK(line_is_from_right(1) && line_is_from_right(1));
    TEST_CHECK(!line_is_from_right(0));
    app_edit(here.document, 0, 1, "");
    TEST_CHECK(line_is_from_right(0));
    static alignas(BK_ARENA_ALIGNMENT_BYTES_MAX) uint8_t memory_of_marks[1U << 12U];
    bk_arena arena = bk_arena_open(memory_of_marks, sizeof(memory_of_marks));
    bk_decorations decorations = bk_decorations_create(&arena, 4);
    TEST_CHECK(bk_decorations_attach(&decorations, here.document) == BK_OK);
    here.how.decorations = &decorations;
    TEST_CHECK(line_is_from_right(0));
    const bk_decoration_options left = {
        .decoration = {.owner = 1, .flags = BK_DECORATION_FROM_LEFT}};
    bk_mark mark;
    TEST_CHECK(bk_decorations_add(&decorations, &left, &mark) == BK_OK);
    TEST_CHECK(!line_is_from_right(0));
    // A view that only paints the ones of somebody else.
    here.how.filter.owner = 2;
    TEST_CHECK(line_is_from_right(0));
    here.how.filter.owner = 1;
    TEST_CHECK(!line_is_from_right(0));
    here.how.decorations = NULL;
    TEST_CHECK(line_is_from_right(0));
    bk_decorations_detach(&decorations, here.document);
    world_close();
}

// The same line is not ordered again, and another text in its place is.
static void a_line_stays_while_nothing_changes(void) {
    world_open("ab \xd7\x90\xd7\x91", BK_ROW_FROM_LEFT);
    TEST_CHECK(row_open(0)); // It is measured here.
    bk_row_order_start(&here.order, &here.projection, &here.how);
    TEST_CHECK(row_open(0));
    bk_row_order_start(&here.order, &here.projection, &here.how);
    TEST_CHECK(here.order.line == 0);
    TEST_CHECK(row_open(0) && here.order.runs_count == 2);
    app_edit(here.document, 3, 7, "cd");
    bk_row_order_start(&here.order, &here.projection, &here.how);
    TEST_CHECK(here.order.line == UINT32_MAX);
    TEST_CHECK(!row_open(0));
    world_close();
}

// An app asks for each box of a row, one by one, and the row is not measured again for each one. A
// row from right to left is against the right side of the screen, so it is with another width.
static void a_row_stays_while_nothing_changes(void) {
    world_open("\xd7\x90\xd7\x91 ab", BK_ROW_FROM_RIGHT);
    TEST_CHECK(row_open(0));
    TEST_CHECK(x_of(0) == 200);
    bk_row_order_start(&here.order, &here.projection, &here.how); // Its line was measured.
    TEST_CHECK(row_open(0));
    bk_row_order_start(&here.order, &here.projection, &here.how);
    TEST_CHECK(row_open(0));
    TEST_CHECK(here.order.was_there);
    here.how.width = 100;
    bk_row_order_start(&here.order, &here.projection, &here.how);
    TEST_CHECK(row_open(0));
    TEST_CHECK(!here.order.was_there);
    TEST_CHECK(x_of(0) == 100);
    world_close();
}

static void without_memory_there_is_no_order(void) {
    world_open("\xd7\x90", BK_ROW_FROM_LEFT);
    bk_arena arena = bk_arena_measure();
    bk_row_order none = bk_row_order_create(&arena, 0);
    TEST_CHECK(arena.used_bytes == 0);
    bk_row_order_start(&none, &here.projection, &here.how);
    const bk_view_row row = bk_projection_row(&here.projection, 0);
    bool is_rough = false;
    TEST_CHECK(!bk_row_order_open(&none, &row, &is_rough));
    world_close();
}

static void a_question_about_no_row(void) {
    (void)x_of(0);
}

static void misuse_stops_the_program(void) {
    world_open("a", BK_ROW_FROM_LEFT);
    TEST_CHECK(!row_open(0));
    TEST_CHECK_ASSERTS(a_question_about_no_row, "own->is_ordered");
    world_close();
}

int main(void) {
    static const test_case cases[] = {
        TEST_CASE(random_rows_equal_the_model),
        TEST_CASE(random_rows_equal_the_model_1),
        TEST_CASE(random_rows_equal_the_model_2),
        TEST_CASE(random_rows_equal_the_model_3),
        TEST_CASE(a_word_in_the_middle),
        TEST_CASE(each_token_is_apart),
        TEST_CASE(a_line_from_right_to_left),
        TEST_CASE(the_text_says_its_direction),
        TEST_CASE(a_direction_stays_while_nothing_changes),
        TEST_CASE(a_line_stays_while_nothing_changes),
        TEST_CASE(a_row_stays_while_nothing_changes),
        TEST_CASE(without_memory_there_is_no_order),
        TEST_CASE(misuse_stops_the_program),
    };
    return test_run(cases, sizeof(cases) / sizeof(cases[0]));
}

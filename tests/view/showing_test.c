// What is left on the screen, in both directions. The vertical one has the screens of Monaco in
// `scroll_test`, and here is what the letters add to it.
#include "view/showing.h"

#include "base/arena.h"
#include "base/result.h"
#include "edit/cursor.h"
#include "test.h"
#include "text/app.h"
#include "text/document.h"
#include "text/marks.h"
#include "view/hints.h"
#include "view/line_walk.h"
#include "view/projection.h"
#include "view/row_order.h"
#include "view/scroll.h"
#include "view/vertical.h"
#include "view/widths.h"

#include <stdalign.h>
#include <stdbool.h>
#include <stddef.h>
#include <stdint.h>

#define UNITS 4U
#define NARROW (10U * UNITS)
#define WIDE (20U * UNITS)
#define ROOM 64U

static alignas(BK_ARENA_ALIGNMENT_BYTES_MAX) uint8_t memory_of_view[1U << 20U];
static uint8_t letters_of_row[ROOM];
static app_memory memory;
static bk_document *document;
static bk_projection projection;
static bk_scroll scroll;
static bk_widths widths;
static bk_row_order *order_now; // Or NULL.

// A screen of 200 pixels, with 20 letters of 10, and three rows.
static void view_open(const char *text, uint32_t row_letters, bool is_measured) {
    memory = (app_memory){.allocations = 0};
    document = app_document(&memory, text, 65536);
    bk_arena arena = bk_arena_open(memory_of_view, sizeof(memory_of_view));
    const bk_projection_limits limits = {
        .spans_max = 256, .zones_max = 2, .tall_max = 2, .hints_max = 4, .hint_text_max = 256};
    projection = bk_projection_create(&arena, &limits);
    widths = bk_widths_create(&arena, 16);
    const bk_line_rules rules = {
        .widths = {.narrow = NARROW, .wide = WIDE, .control = NARROW, .tab_size = 4},
        .letter_widths = is_measured ? &widths : NULL,
        .row_width = row_letters * (uint64_t)NARROW};
    TEST_CHECK(bk_projection_attach(&projection, document, &rules) == BK_OK);
    bk_vertical_row_height_set(&projection, 10);
    scroll = bk_scroll_create(&arena);
    const bk_scroll_options options = {
        .width = 200, .height = 30, .is_cut_at_width = row_letters > 0};
    bk_scroll_attach(&scroll, &projection, &options);
}

static void view_close(void) {
    bk_scroll_detach(&scroll);
    bk_projection_detach(&projection);
    TEST_CHECK(bk_document_destroy(document) == BK_OK);
}

static bk_selection selection_of(uint32_t line, uint32_t from, uint32_t to) {
    return (bk_selection){
        .anchor = {.line = {line}, .column = from}, .place = {.line = {line}, .column = to}};
}

static bool show(const bk_showing *showing) {
    const bk_row_room room = {
        .text = letters_of_row, .bytes_max = ROOM, .units = UNITS, .order = order_now};
    bool is_rough = false;
    bk_showing_do(&scroll, showing, &room, &is_rough);
    return !is_rough;
}

static bool show_one(bk_selection selection) {
    const bk_showing showing = {
        .selections = &selection, .count = 1, .space_left = 30, .space_right = 15};
    return show(&showing);
}

static const char long_line[] = "a\n0123456789012345678901234567890123456789\nb\nc\nd\ne";

static void a_cursor_far_to_the_right(void) {
    view_open(long_line, 0, false);
    TEST_CHECK(show_one(selection_of(1, 30, 30)));
    // 300 pixels, and 15 more, at the end of the 200 that are seen.
    TEST_CHECK(bk_scroll_left(&scroll) == 115);
    TEST_CHECK(show_one(selection_of(1, 28, 28)));
    TEST_CHECK(bk_scroll_left(&scroll) == 115);
    TEST_CHECK(show_one(selection_of(1, 5, 5)));
    TEST_CHECK(bk_scroll_left(&scroll) == 20);
    TEST_CHECK(show_one(selection_of(0, 0, 0)));
    TEST_CHECK(bk_scroll_left(&scroll) == 0);
    view_close();
}

static void several_rows_are_seen_from_their_start(void) {
    view_open(long_line, 0, false);
    TEST_CHECK(show_one(selection_of(1, 30, 30)));
    const bk_selection both = {.anchor = {.line = {0}}, .place = {.line = {1}, .column = 40}};
    bk_showing showing = {.selections = &both, .count = 1, .is_vertical = true};
    TEST_CHECK(show(&showing));
    TEST_CHECK(bk_scroll_left(&scroll) == 115);
    showing.is_vertical = false;
    TEST_CHECK(show(&showing));
    TEST_CHECK(bk_scroll_left(&scroll) == 0);
    // With several cursors it is not even tried.
    TEST_CHECK(show_one(selection_of(1, 30, 30)));
    showing.is_cursors = true;
    TEST_CHECK(show(&showing));
    TEST_CHECK(bk_scroll_left(&scroll) == 115);
    view_close();
}

static void many_cursors(void) {
    view_open(long_line, 0, false);
    bk_selection cursors[3] = {
        selection_of(1, 25, 25), selection_of(1, 22, 24), selection_of(1, 30, 30)};
    bk_showing showing = {
        .selections = cursors, .count = 3, .is_cursors = true, .space_left = 30, .space_right = 15};
    TEST_CHECK(show(&showing));
    TEST_CHECK(bk_scroll_left(&scroll) == 115);
    // From the first one to the last one they do not fit.
    cursors[1] = selection_of(1, 2, 4);
    TEST_CHECK(show(&showing));
    TEST_CHECK(bk_scroll_left(&scroll) == 115);
    // The first ones alone do, from pixel 20, which is seen with 30 more to its left.
    cursors[2] = selection_of(1, 10, 10);
    cursors[0] = selection_of(1, 12, 12);
    TEST_CHECK(show(&showing));
    TEST_CHECK(bk_scroll_left(&scroll) == 0);
    view_close();
}

static void past_the_letters_that_are_painted(void) {
    static char text[201];
    for (uint32_t index = 0; index < 200; index += 1) text[index] = 'x';
    view_open(text, 0, false);
    TEST_CHECK(show_one(selection_of(0, 150, 150)));
    TEST_CHECK(bk_scroll_left(&scroll) == (ROOM * 10U) + 15U - 200U);
    view_close();
}

static void rows_that_wrap_never_move(void) {
    view_open("01234567890123456789012345678901234567890123", 20, false);
    TEST_CHECK(show_one(selection_of(0, 19, 19)));
    TEST_CHECK(bk_scroll_left(&scroll) == 0);
    TEST_CHECK(bk_scroll_width(&scroll) == 200);
    view_close();
}

// Hints and tabs are between the letters. The cursor is before a hint, unless its side says so.
static void what_is_between_the_letters(void) {
    view_open("a\tb0123456789012345", 0, false);
    const bk_hint_options hint = {
        .mark = {.range = {.start = 3, .end = 3}}, .width = 400, .is_after = false};
    bk_mark added;
    TEST_CHECK(bk_projection_hint_add(&projection, &hint, &added) == BK_OK);
    TEST_CHECK(show_one(selection_of(0, 3, 3)));
    TEST_CHECK(bk_scroll_left(&scroll) == 0);
    TEST_CHECK(show_one(selection_of(0, 4, 4)));
    // A tab to column 4, `b`, 100 pixels of the hint, and `0`: 160 and 15 more fit.
    TEST_CHECK(bk_scroll_left(&scroll) == 0);
    TEST_CHECK(show_one(selection_of(0, 9, 9)));
    TEST_CHECK(bk_scroll_left(&scroll) == 210 + 15 - 200);
    view_close();
}

static void a_width_that_is_missing(void) {
    view_open("abc", 0, true);
    TEST_CHECK(!show_one(selection_of(0, 3, 3)));
    TEST_CHECK(widths.missing_count == 3);
    static const char *const names[] = {"a", "b", "c"};
    for (uint32_t index = 0; index < 3; index += 1) {
        bool is_other = false;
        TEST_CHECK(bk_widths_set(&widths, BK_FONT_NORMAL, (const uint8_t *)names[index], 1,
                       120U * UNITS, &is_other) == BK_OK);
    }
    TEST_CHECK(show_one(selection_of(0, 3, 3)));
    TEST_CHECK(bk_scroll_left(&scroll) == 360 + 15 - 200);
    view_close();
}

// Twenty letters to the right, and twenty of Hebrew after them. The end is in the middle.
static void a_row_in_two_directions(void) {
    static alignas(BK_ARENA_ALIGNMENT_BYTES_MAX) uint8_t memory_of_order[4096];
    static const char text[] = "0123456789abcdefghi"
                               "\xD7\x90\xD7\x90\xD7\x90\xD7\x90\xD7\x90"
                               "\xD7\x90\xD7\x90\xD7\x90\xD7\x90\xD7\x90"
                               "\xD7\x90\xD7\x90\xD7\x90\xD7\x90\xD7\x90"
                               "\xD7\x90\xD7\x90\xD7\x90\xD7\x90\xD7\x90";
    view_open(text, 0, false);
    bk_arena arena = bk_arena_open(memory_of_order, sizeof(memory_of_order));
    bk_row_order order = bk_row_order_create(&arena, ROOM);
    const bk_row_order_rules rules = {.row_bytes_max = ROOM, .width = UINT64_C(200) * UNITS};
    bk_row_order_start(&order, &projection, &rules);
    order_now = &order;
    // The end of the text is after its first letters, which are seen.
    TEST_CHECK(show_one(selection_of(0, 59, 59)));
    TEST_CHECK(bk_scroll_left(&scroll) == 190 + 15 - 200);
    // The second letter of Hebrew is almost at the right side of everything.
    TEST_CHECK(show_one(selection_of(0, 21, 21)));
    TEST_CHECK(bk_scroll_left(&scroll) == 380 + 15 - 200);
    // What is selected goes from its first box to the last one.
    TEST_CHECK(show_one(selection_of(0, 51, 59)));
    TEST_CHECK(bk_scroll_left(&scroll) == 190 - 30);
    order_now = NULL;
    view_close();
}

static void to_the_closest_pixel(void) {
    TEST_CHECK(bk_pixels_of(5, 4) == 1);
    TEST_CHECK(bk_pixels_of(6, 4) == 2);
    TEST_CHECK(bk_pixels_of(7, 1) == 7);
    TEST_CHECK(bk_pixels_of(UINT64_MAX / 2U, 1) == UINT32_MAX / 8U);
}

int main(void) {
    static const test_case cases[] = {
        TEST_CASE(a_cursor_far_to_the_right),
        TEST_CASE(several_rows_are_seen_from_their_start),
        TEST_CASE(many_cursors),
        TEST_CASE(past_the_letters_that_are_painted),
        TEST_CASE(rows_that_wrap_never_move),
        TEST_CASE(what_is_between_the_letters),
        TEST_CASE(a_width_that_is_missing),
        TEST_CASE(a_row_in_two_directions),
        TEST_CASE(to_the_closest_pixel),
    };
    return test_run(cases, sizeof(cases) / sizeof(cases[0]));
}

#include "edit/moves.h"

#include "base/result.h"
#include "base/units.h"
#include "edit/cursor.h"
#include "test.h"
#include "text/app.h"
#include "text/document.h"
#include "text/reader.h"

#include <stdbool.h>
#include <stdint.h>

static bk_spot at(uint32_t line, uint32_t column) {
    return (bk_spot){.line = {line}, .column = column};
}

static bk_cursor cursor_at(uint32_t line, uint32_t column) {
    return bk_cursor_of((bk_selection){.anchor = at(line, column), .place = at(line, column)});
}

static bool is_at(const bk_cursor *cursor, uint32_t line, uint32_t column) {
    return bk_spot_is_same(cursor->place, at(line, column));
}

// Accents, a flag and an emoji: the cursor jumps each grapheme at once.
static void left_and_right_by_graphemes(void) {
    app_memory memory = {.allocations = 0};
    bk_document *document = app_document(
        &memory, "e\xCC\x81x\xF0\x9F\x87\xA6\xF0\x9F\x87\xB7\n\xF0\x9F\x90\xB6", 4096);
    const bk_reader reader = bk_document_reader(document);
    const bk_moves moves = {.reader = &reader, .tab_size = 4};
    TEST_CHECK(bk_spot_is_same(bk_moves_right_spot(&moves, at(0, 0)), at(0, 3)));
    TEST_CHECK(bk_spot_is_same(bk_moves_right_spot(&moves, at(0, 4)), at(0, 12)));
    TEST_CHECK(bk_spot_is_same(bk_moves_right_spot(&moves, at(0, 12)), at(1, 0)));
    TEST_CHECK(bk_spot_is_same(bk_moves_left_spot(&moves, at(1, 0)), at(0, 12)));
    TEST_CHECK(bk_spot_is_same(bk_moves_left_spot(&moves, at(0, 12)), at(0, 4)));
    TEST_CHECK(bk_spot_is_same(bk_moves_left_spot(&moves, at(0, 0)), at(0, 0)));
    // Inside of a grapheme, as Monaco counts from there.
    TEST_CHECK(bk_spot_is_same(bk_moves_right_spot(&moves, at(0, 1)), at(0, 3)));
    TEST_CHECK(bk_spot_is_same(bk_moves_left_spot(&moves, at(0, 1)), at(0, 0)));
    TEST_CHECK(bk_moves_units(&moves, at(0, 12)) == 7);
    TEST_CHECK(bk_moves_column_of_units(&moves, at(1, 0).line, 1) == 0);
    TEST_CHECK(bk_moves_column_of_units(&moves, at(1, 0).line, 9) == 4);
    TEST_CHECK(bk_document_destroy(document) == BK_OK);
}

// With sticky tab stops, four spaces of indentation move as one tab.
static void spaces_of_indentation_as_tabs(void) {
    app_memory memory = {.allocations = 0};
    bk_document *document = app_document(&memory, "        x  y\n  \t z", 4096);
    const bk_reader reader = bk_document_reader(document);
    const bk_moves moves = {.reader = &reader, .tab_size = 4, .is_sticky_tab_stops = true};
    const bk_cursor start = cursor_at(0, 0);
    const bk_cursor right = bk_moves_right(&moves, &start, false, 1);
    TEST_CHECK(is_at(&right, 0, 4));
    const bk_cursor left = bk_moves_left(&moves, &right, false, 1);
    TEST_CHECK(is_at(&left, 0, 0));
    const bk_cursor middle = cursor_at(0, 9);
    const bk_cursor after = bk_moves_right(&moves, &middle, false, 1);
    TEST_CHECK(is_at(&after, 0, 10));
    const bk_cursor tab = cursor_at(1, 0);
    const bk_cursor over = bk_moves_right(&moves, &tab, false, 1);
    TEST_CHECK(is_at(&over, 1, 3));
    TEST_CHECK(bk_moves_first_text(&moves, (bk_line){1}) == 4);
    TEST_CHECK(bk_moves_last_text(&moves, (bk_line){0}) == 12);
    TEST_CHECK(bk_document_destroy(document) == BK_OK);
}

// Going down keeps the visible column over a short line and a tab.
static void up_and_down_keep_the_column(void) {
    app_memory memory = {.allocations = 0};
    bk_document *document = app_document(&memory, "abcdef\nab\n\tcdef\n", 4096);
    const bk_reader reader = bk_document_reader(document);
    const bk_moves moves = {.reader = &reader, .tab_size = 4};
    const bk_cursor start = cursor_at(0, 5);
    const bk_cursor short_line = bk_moves_down(&moves, &start, false, 1);
    TEST_CHECK(is_at(&short_line, 1, 2));
    TEST_CHECK(short_line.leftover == 3);
    const bk_cursor tab = bk_moves_down(&moves, &short_line, false, 1);
    TEST_CHECK(is_at(&tab, 2, 2));
    const bk_cursor last = bk_moves_down(&moves, &tab, false, 5);
    TEST_CHECK(is_at(&last, 3, 0));
    const bk_cursor first = bk_moves_up(&moves, &last, true, 9);
    TEST_CHECK(is_at(&first, 0, 0));
    TEST_CHECK(bk_cursor_has_selection(&first));
    const bk_cursor end = bk_moves_end(&moves, &start, false, true);
    const bk_cursor below = bk_moves_down(&moves, &end, false, 2);
    TEST_CHECK(is_at(&below, 2, 5));
    const bk_cursor home = bk_moves_home(&moves, &below, false);
    TEST_CHECK(is_at(&home, 2, 1));
    const bk_cursor home_again = bk_moves_home(&moves, &home, false);
    TEST_CHECK(is_at(&home_again, 2, 0));
    TEST_CHECK(bk_document_destroy(document) == BK_OK);
}

static void blank_lines(void) {
    app_memory memory = {.allocations = 0};
    bk_document *document = app_document(&memory, "a\nb\n \nc\n\nd", 4096);
    const bk_reader reader = bk_document_reader(document);
    const bk_moves moves = {.reader = &reader, .tab_size = 4};
    const bk_cursor start = cursor_at(0, 1);
    const bk_cursor blank = bk_moves_blank_after(&moves, &start, false);
    TEST_CHECK(is_at(&blank, 2, 0));
    const bk_cursor next = bk_moves_blank_after(&moves, &blank, false);
    TEST_CHECK(is_at(&next, 4, 0));
    const bk_cursor last = bk_moves_blank_after(&moves, &next, false);
    TEST_CHECK(is_at(&last, 5, 0));
    const bk_cursor back = bk_moves_blank_before(&moves, &last, false);
    TEST_CHECK(is_at(&back, 4, 0));
    const bk_cursor top = bk_moves_blank_before(&moves, &blank, false);
    TEST_CHECK(is_at(&top, 0, 0));
    TEST_CHECK(bk_document_destroy(document) == BK_OK);
}

int main(void) {
    static const test_case cases[] = {
        TEST_CASE(left_and_right_by_graphemes),
        TEST_CASE(spaces_of_indentation_as_tabs),
        TEST_CASE(up_and_down_keep_the_column),
        TEST_CASE(blank_lines),
    };
    return test_run(cases, sizeof(cases) / sizeof(cases[0]));
}

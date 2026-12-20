#include "edit/cursor.h"

#include "test.h"

#include <stdbool.h>
#include <stdint.h>

static bk_spot at(uint32_t line, uint32_t column) {
    return (bk_spot){.line = {line}, .column = column};
}

static void spots_in_order(void) {
    TEST_CHECK(bk_spot_compare(at(0, 5), at(1, 0)) < 0);
    TEST_CHECK(bk_spot_compare(at(1, 2), at(1, 1)) > 0);
    TEST_CHECK(bk_spot_compare(at(2, 2), at(2, 2)) == 0);
    TEST_CHECK(bk_spot_is_same(at(2, 2), at(2, 2)));
    const bk_selection backwards = {.anchor = at(3, 1), .place = at(1, 4)};
    TEST_CHECK(bk_spot_is_same(bk_selection_first(&backwards), at(1, 4)));
    TEST_CHECK(bk_spot_is_same(bk_selection_last(&backwards), at(3, 1)));
    TEST_CHECK(!bk_selection_is_empty(&backwards));
}

// A word selected by a double click stays selected when the mouse goes behind it.
static void a_word_stays_selected(void) {
    const bk_cursor word = {.start_first = at(0, 4),
        .start_last = at(0, 9),
        .place = at(0, 9),
        .start_kind = BK_START_WORD};
    const bk_cursor behind = bk_cursor_moved(&word, true, at(0, 2), 0);
    const bk_selection selection = bk_cursor_selection(&behind);
    TEST_CHECK(bk_spot_is_same(selection.anchor, at(0, 9)));
    TEST_CHECK(bk_spot_is_same(selection.place, at(0, 2)));
    const bk_cursor after = bk_cursor_moved(&word, true, at(0, 12), 3);
    TEST_CHECK(bk_spot_is_same(bk_cursor_selection(&after).anchor, at(0, 4)));
    TEST_CHECK(after.leftover == 3);
    TEST_CHECK(after.start_kind == BK_START_WORD);
    // Back on the word itself, nothing looks selected from the place, but the word still is.
    const bk_cursor inside = bk_cursor_moved(&word, true, at(0, 4), 0);
    TEST_CHECK(bk_cursor_has_selection(&inside));
}

static void moving_without_selecting_starts_again(void) {
    const bk_cursor word = {.start_first = at(0, 4),
        .start_last = at(0, 9),
        .place = at(0, 9),
        .start_leftover = 2,
        .start_kind = BK_START_WORD};
    const bk_cursor moved = bk_cursor_moved(&word, false, at(1, 1), -1);
    TEST_CHECK(!bk_cursor_has_selection(&moved));
    TEST_CHECK(moved.start_kind == BK_START_LETTER);
    TEST_CHECK(moved.start_leftover == -1);
    TEST_CHECK(moved.leftover == -1);
    const bk_cursor of = bk_cursor_of((bk_selection){.anchor = at(2, 0), .place = at(1, 0)});
    TEST_CHECK(bk_spot_is_same(bk_cursor_selection(&of).anchor, at(2, 0)));
    TEST_CHECK(bk_cursor_has_selection(&of));
}

int main(void) {
    static const test_case cases[] = {
        TEST_CASE(spots_in_order),
        TEST_CASE(a_word_stays_selected),
        TEST_CASE(moving_without_selecting_starts_again),
    };
    return test_run(cases, sizeof(cases) / sizeof(cases[0]));
}

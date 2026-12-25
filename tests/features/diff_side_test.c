#include "features/diff_side.h"

#include "features/diff_world.h"
#include "test.h"

#include <stdbool.h>
#include <stddef.h>
#include <stdint.h>

static void steps_end_for_ever(void) {
    bk_diff_steps steps = {.left = 10};
    TEST_CHECK(bk_diff_steps_take(&steps, 4));
    TEST_CHECK(steps.left == 6);
    steps.waiting = 2;
    TEST_CHECK(bk_diff_steps_take(&steps, 4)); // Up to the last one.
    TEST_CHECK(steps.left == 0);
    TEST_CHECK(steps.waiting == 0);
    TEST_CHECK(bk_diff_steps_take(&steps, 0));
    TEST_CHECK(!bk_diff_steps_take(&steps, 1));
    TEST_CHECK(steps.is_over);
    TEST_CHECK(!bk_diff_steps_take(&steps, 0));
}

static void work_stops_at_zero(void) {
    uint32_t work = 5;
    TEST_CHECK(bk_diff_work_take(&work, 4));
    TEST_CHECK(work == 1);
    TEST_CHECK(!bk_diff_work_take(&work, 1));
    work = 3;
    TEST_CHECK(!bk_diff_work_take(&work, UINT32_MAX));
    TEST_CHECK(work == 0);
}

static void ranges(void) {
    const bk_diff_range first = {.start = 2, .end = 5};
    const bk_diff_range second = {.start = 7, .end = 7};
    TEST_CHECK(bk_diff_range_count(first) == 3);
    TEST_CHECK(!bk_diff_range_is_empty(first));
    TEST_CHECK(bk_diff_range_is_empty(second));
    const bk_diff_range joined = bk_diff_range_join(second, first);
    TEST_CHECK(joined.start == 2);
    TEST_CHECK(joined.end == 7);
    const bk_diff_range moved = bk_diff_range_move(first, -2);
    TEST_CHECK(moved.start == 0);
    TEST_CHECK(moved.end == 3);
}

static void range_before_the_start(void) {
    (void)bk_diff_range_move((bk_diff_range){.start = 1, .end = 4}, -2);
}

static void no_range_starts_before_zero(void) {
    TEST_CHECK_ASSERTS(range_before_the_start, "start >= 0");
}

static void lists_know_when_they_are_full(void) {
    bk_diff_pair items[3];
    bk_diff_list list = {.items = items, .max = 3};
    list_read(&list, "1-2:1-1 4-4:3-5 7-8:8-9");
    TEST_CHECK(!bk_diff_list_add(&list, &items[0]));
    TEST_CHECK(list.count == 3);
    bk_diff_list_reverse(&list);
    LIST_CHECK(&list, "7-8:8-9 4-4:3-5 1-2:1-1");
    list.count = 2;
    bk_diff_list_reverse(&list);
    LIST_CHECK(&list, "4-4:3-5 7-8:8-9");
    items[0] = bk_diff_pair_join(&items[0], &items[1]);
    items[1] = bk_diff_pair_move(&items[1], -3);
    LIST_CHECK(&list, "4-8:3-9 4-5:5-6");
}

// Each blank of `trim` in JavaScript, and its neighbours.
static void blanks_of_javascript(void) {
    static const uint32_t blanks[] = {0x09, 0x0A, 0x0B, 0x0C, 0x0D, 0x20, 0xA0, 0x1680, 0x2000,
        0x2001, 0x2002, 0x2003, 0x2004, 0x2005, 0x2006, 0x2007, 0x2008, 0x2009, 0x200A, 0x2028,
        0x2029, 0x202F, 0x205F, 0x3000, 0xFEFF};
    uint32_t next = 0;
    for (uint32_t letter = 0; letter <= 0x10FFFFU; letter += 1) {
        const bool expected = next < sizeof(blanks) / sizeof(blanks[0]) && letter == blanks[next];
        if (expected) next += 1;
        TEST_CHECK(bk_diff_letter_is_blank(letter) == expected);
    }
    TEST_CHECK(next == sizeof(blanks) / sizeof(blanks[0]));
}

static void letters_of_words(void) {
    uint32_t count = 0;
    uint32_t capitals = 0;
    for (uint32_t letter = 0; letter <= UINT16_MAX; letter += 1) {
        if (letter == '\r') continue; // It is in no text.
        count += bk_diff_letter_is_of_word(letter) ? 1U : 0U;
        capitals += bk_diff_letter_is_capital(letter) ? 1U : 0U;
    }
    TEST_CHECK(count == 26 + 26 + 10);
    TEST_CHECK(capitals == 26);
    TEST_CHECK(bk_diff_letter_is_of_word('0'));
    TEST_CHECK(bk_diff_letter_is_of_word('9'));
    TEST_CHECK(bk_diff_letter_is_of_word('z'));
    TEST_CHECK(!bk_diff_letter_is_of_word('_'));
}

static int64_t score_of(const char *text, uint32_t place) {
    static uint16_t letters[16];
    uint32_t count = 0;
    for (; text[count] != 0; count += 1) letters[count] = (uint8_t)text[count];
    return bk_diff_side_score(&(bk_diff_side){.letters = letters, .count = count}, place);
}

// As `getBoundaryScore` of `linesSliceCharSequence.ts`.
static void where_to_cut_letters(void) {
    TEST_CHECK(score_of("ab", 0) == 10 + 0 + 10);
    TEST_CHECK(score_of("ab", 1) == 0);
    TEST_CHECK(score_of("ab", 2) == 0 + 10 + 10);
    TEST_CHECK(score_of("a\nb", 2) == 150);
    TEST_CHECK(score_of("a\nb", 1) == 0 + 10 + 10);
    TEST_CHECK(score_of("a,b", 2) == 30 + 0 + 10);
    TEST_CHECK(score_of("a;b", 1) == 0 + 30 + 10);
    TEST_CHECK(score_of("a b", 1) == 0 + 3 + 10);
    TEST_CHECK(score_of("a\tb", 2) == 3 + 0 + 10);
    TEST_CHECK(score_of("aB", 1) == 0 + 0 + 10 + 1);
    TEST_CHECK(score_of("Ba", 1) == 0 + 0 + 10);
    TEST_CHECK(score_of("a1", 1) == 10);
    TEST_CHECK(score_of("11", 1) == 0);
    TEST_CHECK(score_of("()", 1) == 2 + 2);
}

static void where_to_cut_lines(void) {
    static const bk_diff_line lines[] = {
        {.indentation = 0}, {.indentation = 4}, {.indentation = 8}};
    const bk_diff_side side = {.lines = lines, .count = 3};
    TEST_CHECK(bk_diff_side_score(&side, 0) == 1000);
    TEST_CHECK(bk_diff_side_score(&side, 1) == 996);
    TEST_CHECK(bk_diff_side_score(&side, 2) == 988);
    TEST_CHECK(bk_diff_side_score(&side, 3) == 992);
}

static void lines_with_and_without_blanks(void) {
    static const bk_diff_line lines[] = {{.text = 1, .whole = 1}, {.text = 1, .whole = 2}};
    const bk_diff_side side = {.lines = lines, .count = 2};
    TEST_CHECK(bk_diff_is_same(&side, 0, &side, 1));
    TEST_CHECK(!bk_diff_side_is_equal(&side, 0, 1));
}

// Of all the letters of two texts, which may be 8 GiB: the products have 66 bits.
static void parts_of_two_wholes(void) {
    const uint64_t most = UINT64_C(1) << 33U;
    TEST_CHECK(bk_diff_part_is_less(1, 4, 1, 3));
    TEST_CHECK(!bk_diff_part_is_less(1, 3, 1, 4));
    TEST_CHECK(!bk_diff_part_is_less(1, 3, 2, 6));
    TEST_CHECK(!bk_diff_part_is_less(0, 3, 0, 6) && bk_diff_part_is_less(0, 3, 1, most));
    TEST_CHECK(!bk_diff_part_is_less((most / 4U) + 1U, most - 2U, most / 8U, most - 2U));
    TEST_CHECK(bk_diff_part_is_less(most / 8U, most - 2U, (most / 4U) + 1U, most - 2U));
    TEST_CHECK(bk_diff_part_is_less(most - 2U, most - 1U, most - 1U, most));
    TEST_CHECK(!bk_diff_part_is_less(most - 1U, most, most - 2U, most - 1U));
    TEST_CHECK(!bk_diff_part_is_less(most, most, most, most));
}

int main(void) {
    static const test_case cases[] = {
        TEST_CASE(parts_of_two_wholes),
        TEST_CASE(steps_end_for_ever),
        TEST_CASE(work_stops_at_zero),
        TEST_CASE(ranges),
        TEST_CASE(no_range_starts_before_zero),
        TEST_CASE(lists_know_when_they_are_full),
        TEST_CASE(blanks_of_javascript),
        TEST_CASE(letters_of_words),
        TEST_CASE(where_to_cut_letters),
        TEST_CASE(where_to_cut_lines),
        TEST_CASE(lines_with_and_without_blanks),
    };
    return test_run(cases, sizeof(cases) / sizeof(cases[0]));
}

#include "features/diff_lines.h"

#include "features/diff_side.h"
#include "features/diff_world.h"
#include "test.h"
#include "text/reader.h"

#include <stdbool.h>
#include <stddef.h>
#include <stdint.h>
#include <string.h>

static void equal_lines_have_one_number(void) {
    diff_world world;
    world_open(&world, "one\n  two\ntwo\n\none", "two  \none\n \t\nTwo\n  two");
    const bk_diff_line *first = world.lines.texts[0].lines;
    const bk_diff_line *second = world.lines.texts[1].lines;
    TEST_CHECK(world.lines.texts[0].count == 5);
    TEST_CHECK(world.lines.texts[1].count == 5);
    TEST_CHECK(first[0].whole == first[4].whole);
    TEST_CHECK(first[0].whole == second[1].whole);
    TEST_CHECK(first[1].text == first[2].text);
    TEST_CHECK(first[1].whole != first[2].whole);
    TEST_CHECK(second[0].text == first[1].text);
    TEST_CHECK(second[0].whole != first[1].whole);
    TEST_CHECK(second[0].whole != first[2].whole);
    TEST_CHECK(second[4].whole == first[1].whole);
    TEST_CHECK(second[2].text == first[3].text); // Only blanks is as nothing.
    TEST_CHECK(second[2].whole != first[3].whole);
    TEST_CHECK(second[3].text != first[2].text);
    world_close(&world);
}

static void what_is_known_of_a_line(void) {
    // The blank of the second line has three bytes, and its letters four and two.
    diff_world world;
    world_open(&world, "\t  a b\t\n\u3000\U0001F600\u00E9 \n", "x");
    const bk_diff_text *text = &world.lines.texts[0];
    const bk_diff_line *lines = text->lines;
    TEST_CHECK(text->count == 3);
    TEST_CHECK(lines[0].start_bytes == 0);
    TEST_CHECK(lines[0].units == 7);
    TEST_CHECK(lines[0].text_start_bytes == 3);
    TEST_CHECK(lines[0].text_units == 3);
    TEST_CHECK(lines[0].indentation == 3);
    TEST_CHECK(lines[0].marks == 2);
    TEST_CHECK(lines[1].start_bytes == 8);
    TEST_CHECK(lines[1].units == 5);
    TEST_CHECK(lines[1].text_start_bytes == 3);
    TEST_CHECK(lines[1].text_units == 3);
    TEST_CHECK(lines[1].indentation == 0); // It is not a space nor a tab.
    TEST_CHECK(lines[2].start_bytes == 19);
    TEST_CHECK(lines[2].units == 0);
    TEST_CHECK(bk_diff_text_line_end(text, 0) == 7);
    TEST_CHECK(bk_diff_text_line_end(text, 1) == 18);
    TEST_CHECK(bk_diff_text_line_end(text, 2) == 19);
    const bk_diff_side side = bk_diff_text_side(text);
    TEST_CHECK(side.lines == lines);
    TEST_CHECK(side.letters == NULL);
    TEST_CHECK(side.count == 3);
    world_close(&world);
}

static void marks_stop_at_five(void) {
    diff_world world;
    world_open(&world, "abcd\nabcde\nabcdef ghi", "");
    const bk_diff_line *lines = world.lines.texts[0].lines;
    TEST_CHECK(lines[0].marks == 4);
    TEST_CHECK(lines[1].marks == BK_DIFF_LINE_MARKS_MAX);
    TEST_CHECK(lines[2].marks == BK_DIFF_LINE_MARKS_MAX);
    world_close(&world);
}

static void the_same_in_parts_of_any_size(void) {
    static const char *const text = "ab\n  cd\u00E9\n\ncd\u00E9\nab ";
    diff_world world;
    world_open(&world, text, "ab\n");
    static bk_diff_line expected[8];
    const uint32_t count = world.lines.texts[0].count;
    memcpy(expected, world.lines.texts[0].lines, count * sizeof(expected[0]));
    static bk_diff_slot slots[1U << 15U];
    TEST_CHECK(bk_diff_lines_slots(WORLD_ITEMS_MAX) <= 1U << 15U);
    for (uint32_t part = 1; part < 9U; part += 1) {
        const bk_reader first = world.lines.texts[0].reader;
        const bk_reader second = world.lines.texts[1].reader;
        bk_diff_lines_open(&world.lines, &first, &second, slots);
        uint32_t calls = 0;
        uint32_t work = part;
        while (!bk_diff_lines_run(&world.lines, &work)) {
            work = part;
            calls += 1;
            TEST_CHECK(calls < 100);
        }
        TEST_CHECK(calls > 0);
        TEST_CHECK(world.lines.texts[0].count == count);
        TEST_CHECK(memcmp(expected, world.lines.texts[0].lines, count * sizeof(expected[0])) == 0);
    }
    world_close(&world);
}

// Many lines with one letter of difference, so that places of the table are shared.
static void many_lines_that_are_all_different(void) {
    static char text[1U << 13U];
    uint32_t size = 0;
    for (uint32_t line = 0; line < 1000; line += 1) {
        text[size] = (char)('a' + (line / 400U));
        text[size + 1U] = (char)('a' + (line / 20U % 20U));
        text[size + 2U] = (char)('a' + (line % 20U));
        text[size + 3U] = '\n';
        size += 4;
    }
    text[size - 1U] = 0;
    diff_world world;
    world_open(&world, text, text);
    const bk_diff_line *first = world.lines.texts[0].lines;
    const bk_diff_line *second = world.lines.texts[1].lines;
    static bool seen[8192];
    for (uint32_t line = 0; line < 1000; line += 1) {
        TEST_CHECK(first[line].whole == second[line].whole);
        TEST_CHECK(first[line].whole < 8192U * 2U);
        const uint32_t place = first[line].whole % 8192U;
        TEST_CHECK(!seen[place]);
        seen[place] = true;
    }
    world_close(&world);
}

// Two texts with the same 32 bits of hash, found by chance. What decides is the text.
static void one_hash_for_two_lines(void) {
    diff_world world;
    world_open(&world, "kiqvqntx\nswkjpjyl", "swkjpjyl\nkiqvqntx");
    const bk_diff_line *first = world.lines.texts[0].lines;
    const bk_diff_line *second = world.lines.texts[1].lines;
    TEST_CHECK(first[0].text != first[1].text);
    TEST_CHECK(first[0].text == second[1].text);
    TEST_CHECK(first[1].text == second[0].text);
    world_close(&world);
}

int main(void) {
    static const test_case cases[] = {
        TEST_CASE(equal_lines_have_one_number),
        TEST_CASE(what_is_known_of_a_line),
        TEST_CASE(marks_stop_at_five),
        TEST_CASE(the_same_in_parts_of_any_size),
        TEST_CASE(many_lines_that_are_all_different),
        TEST_CASE(one_hash_for_two_lines),
    };
    return test_run(cases, sizeof(cases) / sizeof(cases[0]));
}

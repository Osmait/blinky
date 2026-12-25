#include "features/diff_slice.h"

#include "features/diff_lines.h"
#include "features/diff_side.h"
#include "features/diff_world.h"
#include "test.h"

#include <stdbool.h>
#include <stddef.h>
#include <stdint.h>

static const char *const five_lines = "line1: foo\nline2: fizzbuzz\nline3: barr\n"
                                      "line4: hello world\nline5: bazz";

// The lines 1 to 3 of `five_lines`, from 0, up to the start of the next one.
static void world_of_monaco(diff_world *self) {
    world_open(self, five_lines, five_lines);
    const bk_diff_pair lines = {{{.start = 1, .end = 4}, {.start = 1, .end = 4}}};
    world_slices(self, BK_DIFF_SLICE_TO_NEXT, &lines, true);
}

// `translateOffset` of the tests of Monaco. Its columns are places in the line here, from 0.
static void a_place_for_each_letter(void) {
    diff_world world;
    world_of_monaco(&world);
    bk_diff_slice *slice = &world.slices[0];
    static const uint32_t lengths[] = {15, 11, 18};
    static const uint32_t starts[] = {11, 27, 39};
    uint32_t unit = 0;
    for (uint32_t line = 0; line < 3U; line += 1) {
        for (uint32_t column = 0; column <= lengths[line]; column += 1) {
            const bk_diff_place place = bk_diff_slice_place(slice, unit, false);
            TEST_CHECK(place.line == line + 1U);
            TEST_CHECK(place.byte == starts[line] + column);
            TEST_CHECK(place.is_line_start == (column == 0));
            TEST_CHECK(place.is_line_end == (column == lengths[line]));
            unit += 1;
        }
    }
    TEST_CHECK(unit == slice->count);
    const bk_diff_place end = bk_diff_slice_place(slice, unit, true);
    TEST_CHECK(end.line == 4);
    TEST_CHECK(end.byte == 58);
    world_close(&world);
}

// `extendToFullLines` of the tests of Monaco.
static void whole_lines_around_a_range(void) {
    diff_world world;
    world_of_monaco(&world);
    const bk_diff_slice *slice = &world.slices[0];
    TEST_CHECK(bk_diff_slice_line_start(slice, 20) == 16);
    TEST_CHECK(bk_diff_slice_line_after(slice, 25) == 28);
    TEST_CHECK(bk_diff_slice_line_after(slice, 45) == 47);
    // A place where a line starts stays there.
    TEST_CHECK(bk_diff_slice_line_start(slice, 16) == 16);
    TEST_CHECK(bk_diff_slice_line_after(slice, 16) == 16);
    TEST_CHECK(bk_diff_slice_line(slice, 0) == 0);
    TEST_CHECK(bk_diff_slice_line(slice, 15) == 0);
    TEST_CHECK(bk_diff_slice_line(slice, 16) == 1);
    TEST_CHECK(bk_diff_slice_line(slice, 47) == 3);
    world_close(&world);
}

static void letters_check(const bk_diff_slice *slice, const char *expected) {
    uint32_t count = 0;
    for (; expected[count] != 0; count += 1) {
        TEST_CHECK(count < slice->count);
        TEST_CHECK(slice->letters[count] == (uint8_t)expected[count]);
    }
    TEST_CHECK(count == slice->count);
}

static void which_part_of_the_lines(void) {
    diff_world world;
    world_open(&world, "a\nb\nc", "a\nx\ny");
    const bk_diff_text *texts = world.lines.texts;
    const bk_diff_pair middle = {{{.start = 1, .end = 2}, {.start = 1, .end = 2}}};
    const bk_diff_pair last = {{{.start = 1, .end = 3}, {.start = 1, .end = 3}}};
    const bk_diff_pair added = {{{.start = 3, .end = 3}, {.start = 1, .end = 3}}};
    TEST_CHECK(bk_diff_slice_kind_of(&texts[0], &texts[1], &middle) == BK_DIFF_SLICE_TO_NEXT);
    TEST_CHECK(bk_diff_slice_kind_of(&texts[0], &texts[1], &last) == BK_DIFF_SLICE_TO_END);
    TEST_CHECK(bk_diff_slice_kind_of(&texts[0], &texts[1], &added) == BK_DIFF_SLICE_FROM_BEFORE);
    world_slices(&world, BK_DIFF_SLICE_TO_NEXT, &middle, false);
    letters_check(&world.slices[1], "x\n");
    world_slices(&world, BK_DIFF_SLICE_TO_END, &last, false);
    letters_check(&world.slices[1], "x\ny");
    world_slices(&world, BK_DIFF_SLICE_FROM_BEFORE, &added, false);
    letters_check(&world.slices[0], "");
    letters_check(&world.slices[1], "\nx\ny");
    const bk_diff_place start = bk_diff_slice_place(&world.slices[1], 0, false);
    TEST_CHECK(start.line == 0);
    TEST_CHECK(start.byte == 1);
    TEST_CHECK(start.is_line_end);
    world_close(&world);
}

static void without_blanks(void) {
    diff_world world;
    world_open(&world, "  ab  \n\t c", "");
    const bk_diff_pair lines = {{{.end = 2}, {.end = 1}}};
    world_slices(&world, BK_DIFF_SLICE_TO_END, &lines, true);
    bk_diff_slice *slice = &world.slices[0];
    letters_check(slice, "ab\nc");
    // Where something starts is after the blanks, and where it ends before them.
    TEST_CHECK(bk_diff_slice_place(slice, 0, true).byte == 0);
    TEST_CHECK(bk_diff_slice_place(slice, 0, false).byte == 2);
    TEST_CHECK(bk_diff_slice_place(slice, 2, true).byte == 4);
    TEST_CHECK(bk_diff_slice_place(slice, 3, true).byte == 7);
    TEST_CHECK(bk_diff_slice_place(slice, 3, false).byte == 9);
    TEST_CHECK(bk_diff_slice_place(slice, 4, true).byte == 10);
    bk_diff_slice_rewind(slice);
    TEST_CHECK(bk_diff_slice_place(slice, 0, false).byte == 2);
    world_close(&world);
}

static void letters_of_several_units(void) {
    // An emoji with a colour of skin has four units, and an `e` with an accent apart has two.
    diff_world world;
    world_open(&world, "a\U0001F44D\U0001F3FDe\u0301b", "ab");
    bk_diff_slice *slice = &world.slices[0];
    static const bool cuts[] = {true, true, false, false, false, true, false, true, true};
    static const uint32_t bytes[] = {0, 1, 3, 5, 7, 9, 10, 12, 13};
    TEST_CHECK(slice->count == 8);
    TEST_CHECK(!slice->is_plain);
    TEST_CHECK(slice->letters[1] == 0xD83DU);
    TEST_CHECK(slice->letters[2] == 0xDC4DU);
    for (uint32_t unit = 0; unit <= 8U; unit += 1) {
        TEST_CHECK(bk_diff_slice_is_cut(slice, unit) == cuts[unit]);
        if (cuts[unit]) TEST_CHECK(bk_diff_slice_place(slice, unit, false).byte == bytes[unit]);
    }
    TEST_CHECK(world.slices[1].is_plain);
    TEST_CHECK(bk_diff_slice_is_cut(&world.slices[1], 1));
    world_close(&world);
}

static void word_check(
    const bk_diff_slice *slice, uint32_t unit, bool is_part, uint32_t start, uint32_t end) {
    bk_diff_range word = {0};
    TEST_CHECK(bk_diff_slice_word(slice, unit, is_part, &word) == (end > start));
    TEST_CHECK(word.start == start);
    TEST_CHECK(word.end == end);
}

static void words_and_their_parts(void) {
    diff_world world;
    world_open(&world, "fooBar9 _x", "");
    const bk_diff_slice *slice = &world.slices[0];
    word_check(slice, 0, false, 0, 7);
    word_check(slice, 6, false, 0, 7);
    word_check(slice, 7, false, 0, 0);
    word_check(slice, 8, false, 0, 0);
    word_check(slice, 9, false, 9, 10);
    word_check(slice, 10, false, 0, 0);
    word_check(slice, 1, true, 0, 3);
    word_check(slice, 5, true, 3, 7);
    word_check(slice, 4, true, 3, 7);
    world_close(&world);
}

static void too_much_does_not_fit(void) {
    diff_world world;
    world_open(&world, "0123456789\nab", "");
    static uint16_t letters[13];
    bk_diff_slice slice = world.slices[0];
    const bk_diff_range lines = {.start = 0, .end = 2};
    slice.letters = letters;
    slice.units_max = 14; // With a line break for each line.
    TEST_CHECK(
        bk_diff_slice_open(&slice, &world.lines.texts[0], BK_DIFF_SLICE_TO_END, lines, false));
    TEST_CHECK(slice.count == 13);
    slice.units_max = 13;
    TEST_CHECK(
        !bk_diff_slice_open(&slice, &world.lines.texts[0], BK_DIFF_SLICE_TO_END, lines, false));
    slice.units_max = 14;
    slice.lines_max = 2; // With the start of the next one.
    TEST_CHECK(
        !bk_diff_slice_open(&slice, &world.lines.texts[0], BK_DIFF_SLICE_TO_END, lines, false));
    world_close(&world);
}

int main(void) {
    static const test_case cases[] = {
        TEST_CASE(a_place_for_each_letter),
        TEST_CASE(whole_lines_around_a_range),
        TEST_CASE(which_part_of_the_lines),
        TEST_CASE(without_blanks),
        TEST_CASE(letters_of_several_units),
        TEST_CASE(words_and_their_parts),
        TEST_CASE(too_much_does_not_fit),
    };
    return test_run(cases, sizeof(cases) / sizeof(cases[0]));
}

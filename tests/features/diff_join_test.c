#include "features/diff_join.h"

#include "features/diff_lines.h"
#include "features/diff_side.h"
#include "features/diff_world.h"
#include "test.h"

#include <math.h>
#include <stdbool.h>
#include <stddef.h>
#include <stdint.h>
#include <stdio.h>
#include <string.h>

static void near_ones(void) {
    diff_world world;
    world_open(&world, "", "");
    list_read(&world.list, "0-1:0-1 3-4:3-4 7-8:7-8");
    bk_diff_join_near(&world.list);
    LIST_CHECK(&world.list, "0-4:0-4 7-8:7-8"); // Two between them is near, and three is not.
    list_read(&world.list, "0-1:0-1 9-9:3-4");
    bk_diff_join_near(&world.list);
    LIST_CHECK(&world.list, "0-9:0-4"); // One of the sides is enough.
    list_read(&world.list, "");
    bk_diff_join_near(&world.list);
    LIST_CHECK(&world.list, "");
    world_close(&world);
}

static void lines_join(const char *gap, const char *before, const char *after) {
    static char text[256];
    (void)snprintf(text, sizeof(text), "a\nb\nc\n%s\nd\ne\nf", gap);
    diff_world world;
    world_open(&world, text, text);
    const bk_diff_side sides[BK_DIFF_SIDES] = {
        bk_diff_text_side(&world.lines.texts[0]), bk_diff_text_side(&world.lines.texts[1])};
    list_read(&world.list, before);
    bk_diff_join_lines(sides, &world.list);
    LIST_CHECK(&world.list, after);
    world_close(&world);
}

static void large_changes_with_very_little_between_them(void) {
    lines_join("  }", "0-3:0-3 4-5:4-5", "0-5:0-5");
    lines_join("abcd", "0-3:0-3 4-5:4-5", "0-5:0-5");
    lines_join("abcde", "0-3:0-3 4-5:4-5", "0-3:0-3 4-5:4-5");
    // Five lines are not enough, and either of the two may have the six.
    lines_join("}", "1-3:0-3 4-5:4-5", "1-3:0-3 4-5:4-5");
    lines_join("}", "2-3:2-3 4-7:4-7", "2-7:2-7");
    lines_join("ab\ncd", "0-3:0-3 5-6:5-6", "0-6:0-6");
    lines_join("ab\ncde", "0-3:0-3 5-6:5-6", "0-3:0-3 5-6:5-6");
}

// The formula as Monaco writes it, with the `pow` of this machine.
static double power(double number) {
    return pow(number, 1.5);
}

static double size_of(uint64_t units) {
    return units < 130U ? (double)units : 130.0;
}

static void the_formula_of_monaco(void) {
    test_random random = {.state = 1};
    uint32_t long_ones = 0;
    for (uint32_t time = 0; time < 1000000U; time += 1) {
        uint64_t sizes[2][BK_DIFF_SIDES];
        for (uint32_t at = 0; at < 4U; at += 1) {
            sizes[at / 2U][at % 2U] = test_random_next(&random) % 150U;
        }
        const double before = power(power(size_of(sizes[0][0])) + power(size_of(sizes[0][1])));
        const double after = power(power(size_of(sizes[1][0])) + power(size_of(sizes[1][1])));
        const bool is_long = before + after > power(power(130.0)) * 1.3;
        TEST_CHECK(bk_diff_join_is_long(sizes[0], sizes[1]) == is_long);
        long_ones += is_long ? 1U : 0U;
    }
    TEST_CHECK(long_ones > 100000U);
    TEST_CHECK(long_ones < 900000U);
    const uint64_t huge[BK_DIFF_SIDES] = {UINT64_MAX, UINT64_MAX};
    const uint64_t nothing[BK_DIFF_SIDES] = {0, 0};
    TEST_CHECK(bk_diff_join_is_long(huge, nothing));
    TEST_CHECK(!bk_diff_join_is_long(nothing, nothing));
}

// `x` for each letter that changed, and the gap in the middle.
static void long_join(const char *gap, uint32_t first, uint32_t second, uint32_t expected) {
    static char text[2048];
    const uint32_t size = (uint32_t)strlen(gap);
    memset(text, 'x', sizeof(text));
    memcpy(&text[first], gap, size);
    text[first + size + second] = 0;
    diff_world world;
    world_open(&world, text, text);
    const bk_diff_pair pairs[2] = {{{{.end = first}, {.end = first}}},
        {{{.start = first + size, .end = first + size + second},
            {.start = first + size, .end = first + size + second}}}};
    TEST_CHECK(bk_diff_list_add(&world.list, &pairs[0]));
    TEST_CHECK(bk_diff_list_add(&world.list, &pairs[1]));
    bk_diff_join_long(world.slices, &world.list);
    TEST_CHECK(world.list.count == expected);
    world_close(&world);
}

static void long_changes_with_a_short_text_between_them(void) {
    long_join("12345678901234567890", 130, 130, 1);
    long_join("123456789012345678901", 130, 130, 2);
    long_join(" 12345678901234567890\n", 130, 130, 1); // The blanks at its ends do not count.
    long_join("1234\n5678", 130, 130, 2);
    long_join("12\n34", 130, 130, 1); // Here the edges of the lines go with their changes.
    long_join("1234", 10, 10, 2);
    long_join("\n\n\n\n\n", 130, 130, 1);
    long_join("\n\n\n\n\n\n", 130, 130, 2);
}

static void a_few_letters_at_the_edge_of_a_line(void) {
    static char text[256];
    memset(text, 'x', 200);
    memcpy(text, "ab \n", 4);
    memcpy(&text[4], "abc", 3);
    memcpy(&text[120], ");\n", 3);
    text[200] = 0;
    diff_world world;
    world_open(&world, text, text);
    list_read(&world.list, "7-120:7-120");
    bk_diff_join_long(world.slices, &world.list);
    LIST_CHECK(&world.list, "4-123:4-123");
    // With a hundred letters in both sides it is not long enough.
    list_read(&world.list, "7-57:7-57");
    bk_diff_join_long(world.slices, &world.list);
    LIST_CHECK(&world.list, "7-57:7-57");
    // It never goes over the change before it.
    list_read(&world.list, "7-58:7-58");
    bk_diff_join_long(world.slices, &world.list);
    LIST_CHECK(&world.list, "4-58:4-58");
    list_read(&world.list, "5-6:5-6 7-58:7-58");
    bk_diff_join_long(world.slices, &world.list);
    LIST_CHECK(&world.list, "5-58:5-58");
    // Four letters are too many.
    list_read(&world.list, "8-119:8-119");
    bk_diff_join_long(world.slices, &world.list);
    LIST_CHECK(&world.list, "8-123:8-123");
    list_read(&world.list, "8-117:8-117");
    bk_diff_join_long(world.slices, &world.list);
    LIST_CHECK(&world.list, "8-117:8-117");
    world_close(&world);
}

int main(void) {
    static const test_case cases[] = {
        TEST_CASE(near_ones),
        TEST_CASE(large_changes_with_very_little_between_them),
        TEST_CASE(the_formula_of_monaco),
        TEST_CASE(long_changes_with_a_short_text_between_them),
        TEST_CASE(a_few_letters_at_the_edge_of_a_line),
    };
    return test_run(cases, sizeof(cases) / sizeof(cases[0]));
}

#include "features/diff_shift.h"

#include "features/diff_lines.h"
#include "features/diff_side.h"
#include "features/diff_world.h"
#include "test.h"

#include <stddef.h>
#include <stdint.h>

static void letters_shift(
    const char *original, const char *modified, const char *before, const char *after) {
    diff_world world;
    world_open(&world, original, modified);
    bk_diff_side sides[BK_DIFF_SIDES];
    world_sides(&world, sides);
    list_read(&world.list, before);
    bk_diff_shift(sides, &world.list);
    LIST_CHECK(&world.list, after);
    world_close(&world);
}

static void lines_shift(
    const char *original, const char *modified, const char *before, const char *after) {
    diff_world world;
    world_open(&world, original, modified);
    const bk_diff_side sides[BK_DIFF_SIDES] = {
        bk_diff_text_side(&world.lines.texts[0]), bk_diff_text_side(&world.lines.texts[1])};
    list_read(&world.list, before);
    bk_diff_shift(sides, &world.list);
    LIST_CHECK(&world.list, after);
    world_close(&world);
}

static void two_that_can_touch_are_one(void) {
    // `b` and `ab` were added around an `a` that is also in them.
    letters_shift("xay", "xabaaby", "1-1:1-3 2-2:4-6", "2-2:2-6");
    // Without room to touch, there are still two.
    letters_shift("xay", "xbacy", "1-1:1-2 2-2:3-4", "1-1:1-2 2-2:3-4");
}

static void the_best_place_is_after_a_separator(void) {
    // The new thing is ` b,`, and not `b, ` nor `, b`.
    letters_shift("f(a, c)", "f(a, b, c)", "5-5:5-8", "4-4:4-7");
    letters_shift("f(a, c)", "f(a, b, c)", "3-3:3-6", "4-4:4-7");
    // A whole line goes from its start.
    letters_shift("a\nb\n", "a\nx\nb\n", "1-1:1-3", "2-2:2-4");
}

static void lines_go_where_there_are_fewer_blanks(void) {
    lines_shift("{\n  a\n}\n{\n  b\n}", "{\n  a\n}\n{\n  a\n}\n{\n  b\n}", "1-1:1-4", "0-0:0-3");
    lines_shift("a\n  b\n  b\nc", "a\n  b\nc", "2-3:2-2", "1-2:1-1");
}

static void a_change_of_both_sides_stays(void) {
    letters_shift("aab", "aac", "2-3:2-3", "2-3:2-3");
    letters_shift("", "", "", "");
}

// It goes 99 places to the left at most, and 100 to the right. Between places that are as good, it
// takes the first one.
static void it_does_not_go_too_far(void) {
    static char original[512];
    static char modified[512];
    for (uint32_t at = 0; at < 400U; at += 1) original[at] = modified[at] = 'a';
    original[0] = modified[0] = ' ';
    modified[400] = 'a';
    letters_shift(original, modified, "50-50:50-51", "1-1:1-2");
    letters_shift(original, modified, "100-100:100-101", "1-1:1-2");
    letters_shift(original, modified, "101-101:101-102", "2-2:2-3");
    original[0] = modified[0] = 'a';
    original[400] = ',';
    modified[401] = ',';
    letters_shift(original, modified, "300-300:300-301", "400-400:400-401");
    letters_shift(original, modified, "299-299:299-300", "200-200:200-201");
}

int main(void) {
    static const test_case cases[] = {
        TEST_CASE(two_that_can_touch_are_one),
        TEST_CASE(the_best_place_is_after_a_separator),
        TEST_CASE(lines_go_where_there_are_fewer_blanks),
        TEST_CASE(a_change_of_both_sides_stays),
        TEST_CASE(it_does_not_go_too_far),
    };
    return test_run(cases, sizeof(cases) / sizeof(cases[0]));
}

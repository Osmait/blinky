#include "features/diff_words.h"

#include "features/diff_side.h"
#include "features/diff_world.h"
#include "test.h"

#include <stdbool.h>
#include <stddef.h>
#include <stdint.h>

static void words_grow(const char *original, const char *modified, bool is_part, const char *before,
    const char *after) {
    diff_world world;
    world_open(&world, original, modified);
    bk_diff_pair items[64];
    bk_diff_list list = {.items = items, .max = 64};
    list_read(&list, before);
    TEST_CHECK(bk_diff_words(world.slices, &list, is_part, &world.list, &world.made));
    LIST_CHECK(&world.made, after);
    world_close(&world);
}

static void most_of_a_word_is_all_of_it(void) {
    // `word` to `wxyz`: one letter of four stays.
    words_grow("a word b", "a wxyz b", false, "3-6:3-6", "2-6:2-6");
    // `words` to `wordy`: four of five stay.
    words_grow("words", "wordy", false, "4-5:4-5", "4-5:4-5");
    // Two thirds is not enough to be the same word any more: 4 of 6 letters.
    words_grow("abc", "abx", false, "2-3:2-3", "2-3:2-3");
    words_grow("abcd", "abxy", false, "2-4:2-4", "0-4:0-4");
    words_grow("", "", false, "", "");
}

static void any_change_of_a_part_is_all_of_it(void) {
    words_grow("fooBarBaz", "fooBaxBaz", true, "5-6:5-6", "3-6:3-6");
    words_grow("fooBarBaz", "fooBarBaz", true, "", "");
}

static void changes_in_parts_that_start_with_a_capital(void) {
    words_grow("xBarfoo", "yBarfox", true, "0-1:0-1 6-7:6-7", "0-7:0-7");
    words_grow("aaaBcdefBghi", "aaaBcxefBgxi", true, "5-6:5-6 10-11:10-11", "3-12:3-12");
}

static void too_many_do_not_fit(void) {
    diff_world world;
    world_open(&world, "ab cd", "ax cy");
    bk_diff_pair items[4];
    bk_diff_list list = {.items = items, .max = 4};
    list_read(&list, "1-2:1-2 4-5:4-5");
    TEST_CHECK(bk_diff_words(world.slices, &list, false, &world.list, &world.made));
    LIST_CHECK(&world.made, "0-2:0-2 3-5:3-5");
    world.made.max = 1;
    TEST_CHECK(!bk_diff_words(world.slices, &list, false, &world.list, &world.made));
    world.made.max = WORLD_ITEMS_MAX;
    world.list.max = 1;
    TEST_CHECK(!bk_diff_words(world.slices, &list, false, &world.list, &world.made));
    world_close(&world);
}

static void whole(
    const char *original, const char *modified, const char *before, const char *after) {
    diff_world world;
    world_open(&world, original, modified);
    list_read(&world.list, before);
    bk_diff_words_whole(world.slices, &world.list);
    LIST_CHECK(&world.list, after);
    world_close(&world);
}

static void no_letter_is_cut(void) {
    // Two faces with the same first half.
    whole("a\U0001F600b", "a\U0001F601b", "2-3:2-3", "1-3:1-3");
    // An accent more goes with its letter.
    whole("xey", "xe\u0301y", "2-2:2-3", "1-2:1-3");
    // Two changes in one letter are one: the men of a family, and not the woman between them.
    whole("\U0001F468\u200D\U0001F469\u200D\U0001F466",
        "\U0001F469\u200D\U0001F469\u200D\U0001F467", "1-2:1-2 7-8:7-8", "0-8:0-8");
    // Two that are apart stay so.
    whole("\U0001F600a\U0001F600", "\U0001F601a\U0001F601", "1-2:1-2 4-5:4-5", "0-2:0-2 3-5:3-5");
    // With letters of one unit there is nothing to do.
    whole("abc", "axc", "1-2:1-2", "1-2:1-2");
}

static void what_is_between_two_changes_is_the_same(void) {
    whole("a1b2c", "a34b56c", "1-2:1-3 3-4:4-6", "1-2:1-3 3-4:4-6");
    whole("a1b2c", "a34x56c", "1-2:1-3 3-4:4-6", "1-4:1-6"); // `b` is not `x`.
    whole("a1b2c", "a34b56c", "1-2:1-3 3-4:5-6", "1-4:1-6"); // They are not as long.
    // Before the first one, and after the last one.
    whole("ab", "xb", "1-1:1-1", "0-1:0-1");
    whole("ab", "ax", "1-1:1-1", "1-2:1-2");
    whole("ab", "abc", "0-1:0-1", "0-2:0-3");
}

int main(void) {
    static const test_case cases[] = {
        TEST_CASE(most_of_a_word_is_all_of_it),
        TEST_CASE(any_change_of_a_part_is_all_of_it),
        TEST_CASE(changes_in_parts_that_start_with_a_capital),
        TEST_CASE(too_many_do_not_fit),
        TEST_CASE(no_letter_is_cut),
        TEST_CASE(what_is_between_two_changes_is_the_same),
    };
    return test_run(cases, sizeof(cases) / sizeof(cases[0]));
}

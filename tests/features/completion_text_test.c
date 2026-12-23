#include "features/completion_text.h"

#include "rules/names.h"
#include "test.h"

#include <stdbool.h>
#include <stddef.h>
#include <stdint.h>
#include <string.h>

static bk_name name(const char *text) {
    return (bk_name){.text = (const uint8_t *)text, .size = (uint32_t)strlen(text)};
}

static void goes_before(const char *a, const char *b) {
    TEST_CHECK(bk_completion_text_compare(name(a), name(b)) < 0);
    TEST_CHECK(bk_completion_text_compare(name(b), name(a)) > 0);
    TEST_CHECK(bk_completion_text_key(name(a)) <= bk_completion_text_key(name(b)));
}

static void texts_go_by_units(void) {
    goes_before("", "a");
    goes_before("a", "ab");
    goes_before("Z", "a");
    goes_before("z", "\u00E9");
    goes_before("abcdefgh1", "abcdefgh2");
    // U+E000 is one unit, after the halves of a letter of two.
    goes_before("\uD7FF", "\U0001F600");
    goes_before("\U0001F600", "\uE000");
    goes_before("\U0010FFFF", "\uFFFD");
    goes_before("\U0001F600", "\U0001F601");
    TEST_CHECK(bk_completion_text_compare(name("abc"), name("abc")) == 0);
    TEST_CHECK(bk_completion_text_key(name("\U0001F600")) < bk_completion_text_key(name("\uE000")));
}

static void alike(const char *a, const char *b, bool is_alike) {
    TEST_CHECK(bk_completion_text_is_alike(name(a), name(b)) == is_alike);
    TEST_CHECK(bk_completion_text_is_alike(name(b), name(a)) == is_alike);
}

static void texts_that_only_change_the_case(void) {
    alike("", "", true);
    alike("fooBar", "FOObar", true);
    alike("foo", "fooo", false);
    alike("foo", "fob", false);
    alike("f\u00C9", "F\u00E9", true);
    alike("\u0130", "i\u0307", true);
    alike("\u212A", "k", true); // The sign of the kelvin.
    alike("a\u00E9b", "a\u00E9c", false);
    // The last sigma of a word, which is the last one in both or in none.
    alike("\u039F\u03A3", "\u03BF\u03C2", true);
    alike("\u039F\u03A3", "\u03BF\u03C3", false);
    // Monaco compares the second halves, which have no case.
    alike("\U00010400", "\U00010428", false);
}

static void a_text_in_lower_case(void) {
    static const char *const texts[][2] = {{"", ""}, {"fooBar_Z[@`{", "foobar_z[@`{"},
        {"\u00C9A", "\u00E9a"}, {"A\u0130", "ai\u0307"}, {"A\u039F\u03A3", "a\u03BF\u03C2"}};
    for (uint32_t index = 0; index < sizeof(texts) / sizeof(texts[0]); index += 1) {
        const bk_name wanted = name(texts[index][1]);
        uint8_t made[32] = {0};
        for (uint32_t room = 0; room < 16; room += 1) {
            memset(made, 0xFF, sizeof(made));
            TEST_CHECK(bk_completion_text_lower(name(texts[index][0]), made, room) == wanted.size);
            TEST_CHECK(made[room] == 0xFF);
        }
        const bk_name lower = {.text = made, .size = wanted.size};
        TEST_CHECK(bk_completion_text_is_same(lower, wanted));
    }
}

static void what_is_a_number(void) {
    static const char *const numbers[] = {"", " ", "0", "12", "1.", ".5", "1.5e10", "1e+5", "-3",
        "+3", "0x1F", "0b10", "0o17", "0XaB", "Infinity", "-Infinity", " 7\t"};
    static const char *const others[] = {"a", "1a", ".", "e5", "1e", "1e+", "0x", "0b2", "-0x1",
        "infinity", "1_000", "--1", "1 2", "0o8", "NaN", "\u0661"};
    for (size_t at = 0; at < sizeof(numbers) / sizeof(numbers[0]); at += 1) {
        TEST_CHECK(bk_completion_text_is_number(name(numbers[at])));
    }
    for (size_t at = 0; at < sizeof(others) / sizeof(others[0]); at += 1) {
        TEST_CHECK(!bk_completion_text_is_number(name(others[at])));
    }
}

static void units_from_the_end(void) {
    const bk_name text = name("a\u00E9\U0001F600b");
    TEST_CHECK(bk_completion_text_units(text) == 5);
    TEST_CHECK(bk_completion_text_from_end(text, 0) == text.size);
    TEST_CHECK(bk_completion_text_from_end(text, 1) == text.size - 1U);
    // The middle of a letter is its start.
    TEST_CHECK(bk_completion_text_from_end(text, 2) == text.size - 5U);
    TEST_CHECK(bk_completion_text_from_end(text, 3) == text.size - 5U);
    TEST_CHECK(bk_completion_text_from_end(text, 4) == 1);
    TEST_CHECK(bk_completion_text_from_end(text, 5) == 0);
    TEST_CHECK(bk_completion_text_from_end(text, 50) == 0);
}

static void the_same_text(void) {
    TEST_CHECK(bk_completion_text_is_same(name("foo"), name("foo")));
    TEST_CHECK(!bk_completion_text_is_same(name("foo"), name("Foo")));
    TEST_CHECK(!bk_completion_text_is_same(name("foo"), name("fo")));
    TEST_CHECK(bk_completion_text_hash(name("foo")) == bk_completion_text_hash(name("foo")));
    TEST_CHECK(bk_completion_text_hash(name("foo")) != bk_completion_text_hash(name("oof")));
}

int main(void) {
    static const test_case cases[] = {
        TEST_CASE(texts_go_by_units),
        TEST_CASE(texts_that_only_change_the_case),
        TEST_CASE(a_text_in_lower_case),
        TEST_CASE(what_is_a_number),
        TEST_CASE(units_from_the_end),
        TEST_CASE(the_same_text),
    };
    return test_run(cases, sizeof(cases) / sizeof(cases[0]));
}

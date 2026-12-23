#include "features/fuzzy_text.h"

#include "rules/names.h"
#include "test.h"

#include <stdbool.h>
#include <stddef.h>
#include <stdint.h>
#include <string.h>

static bk_name name(const char *text) {
    return (bk_name){.text = (const uint8_t *)text, .size = (uint32_t)strlen(text)};
}

static bk_fuzzy_text read(const char *text) {
    bk_fuzzy_text read;
    bk_fuzzy_read(&read, name(text));
    return read;
}

static void units_are(const uint16_t *units, uint32_t count, const uint16_t *expected) {
    uint32_t at = 0;
    while (expected[at] != 0) {
        TEST_CHECK(at < count);
        TEST_CHECK(units[at] == expected[at]);
        at += 1;
    }
    TEST_CHECK(at == count);
}

#define UNITS_CHECK(text, ...)                                                                     \
    units_are((text).units, (text).count, (const uint16_t[]){__VA_ARGS__, 0})
#define LOWER_CHECK(text, ...)                                                                     \
    units_are((text).lower, (text).lower_count, (const uint16_t[]){__VA_ARGS__, 0})

static void plain_letters(void) {
    const bk_fuzzy_text text = read("aB_9");
    UNITS_CHECK(text, 'a', 'B', '_', '9');
    LOWER_CHECK(text, 'a', 'b', '_', '9');
    TEST_CHECK(read("").count == 0);
}

static void letters_of_two_units(void) {
    const bk_fuzzy_text text = read("\U00010400x"); // A capital of Deseret.
    UNITS_CHECK(text, 0xD801, 0xDC00, 'x');
    LOWER_CHECK(text, 0xD801, 0xDC28, 'x');
}

static void a_letter_that_grows(void) {
    const bk_fuzzy_text text = read("\u0130x");
    UNITS_CHECK(text, 0x130, 'x');
    LOWER_CHECK(text, 'i', 0x307, 'x');
}

static void the_last_sigma(void) {
    LOWER_CHECK(read("\u039F\u03A3"), 0x3BF, 0x3C2);
    LOWER_CHECK(read("\u039F\u03A3."), 0x3BF, 0x3C2, '.');
    LOWER_CHECK(read("\u039F\u03A3\u039F"), 0x3BF, 0x3C3, 0x3BF);
    LOWER_CHECK(read("\u03A3"), 0x3C3);
}

static void what_was_cut_still_counts(void) {
    // The sigma is the last letter that is kept, and the one after it decides what it is.
    char text[2U * BK_FUZZY_UNITS_MAX] = {0};
    memset(text, 'a', BK_FUZZY_UNITS_MAX - 1U);
    text[BK_FUZZY_UNITS_MAX - 1U] = '\xCE';
    text[BK_FUZZY_UNITS_MAX] = '\xA3';
    TEST_CHECK(read(text).lower[BK_FUZZY_UNITS_MAX - 1U] == 0x3C2);
    text[BK_FUZZY_UNITS_MAX + 1U] = 'b';
    bk_fuzzy_text cut = read(text);
    TEST_CHECK(cut.count == BK_FUZZY_UNITS_MAX);
    TEST_CHECK(cut.lower[BK_FUZZY_UNITS_MAX - 1U] == 0x3C3);
    bk_fuzzy_text swapped;
    bk_fuzzy_swap(&cut, 0, &swapped);
    TEST_CHECK(swapped.lower[BK_FUZZY_UNITS_MAX - 1U] == 0x3C3);
    // A letter of two units that does not fit is not kept in part.
    memcpy(&text[BK_FUZZY_UNITS_MAX - 1U], "\U0001F600", 5);
    cut = read(text);
    TEST_CHECK(cut.count == BK_FUZZY_UNITS_MAX - 1U);
    TEST_CHECK(cut.count > BK_FUZZY_LETTERS_MAX);
}

static void swapping_neighbours(void) {
    bk_fuzzy_text swapped;
    bk_fuzzy_text text = read("aBc");
    bk_fuzzy_swap(&text, 1, &swapped);
    UNITS_CHECK(swapped, 'a', 'c', 'B');
    LOWER_CHECK(swapped, 'a', 'c', 'b');
    // The sigma is the last letter now, and it was not.
    text = read("\u039F\u03A3\u0391");
    bk_fuzzy_swap(&text, 1, &swapped);
    LOWER_CHECK(swapped, 0x3BF, 0x3B1, 0x3C2);
    // Half a letter has no lower case.
    text = read("x\U00010400");
    bk_fuzzy_swap(&text, 0, &swapped);
    UNITS_CHECK(swapped, 0xD801, 'x', 0xDC00);
    LOWER_CHECK(swapped, 0xD801, 'x', 0xDC00);
}

static void the_letters_of_a_part_are_in_the_whole(void) {
    const char *const words[] = {"getElement", "\u039F\u0394\u039F\u03A3", "\U00010400\U0001F600",
        "a-b_c.d 12", "\u0130stanbul"};
    for (size_t at = 0; at < sizeof(words) / sizeof(words[0]); at += 1) {
        const uint64_t whole = bk_fuzzy_letters(name(words[at]));
        const bk_fuzzy_text text = read(words[at]);
        for (uint32_t start = 0; start <= text.count; start += 1) {
            TEST_CHECK((bk_fuzzy_letters_from(&text, start) & ~whole) == 0);
        }
        bk_fuzzy_text swapped;
        for (uint32_t from = 0; from + 1U < text.count; from += 1) {
            bk_fuzzy_swap(&text, from, &swapped);
            TEST_CHECK(bk_fuzzy_letters_from(&swapped, 0) == bk_fuzzy_letters_from(&text, 0));
        }
    }
    const bk_fuzzy_text other = read("xyz");
    TEST_CHECK((bk_fuzzy_letters_from(&other, 0) & ~bk_fuzzy_letters(name("getElement"))) != 0);
}

int main(void) {
    static const test_case cases[] = {
        TEST_CASE(plain_letters),
        TEST_CASE(letters_of_two_units),
        TEST_CASE(a_letter_that_grows),
        TEST_CASE(the_last_sigma),
        TEST_CASE(what_was_cut_still_counts),
        TEST_CASE(swapping_neighbours),
        TEST_CASE(the_letters_of_a_part_are_in_the_whole),
    };
    return test_run(cases, sizeof(cases) / sizeof(cases[0]));
}

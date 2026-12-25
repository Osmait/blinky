#include "large/count.h"

#include "test.h"

#include <stdbool.h>
#include <stdint.h>
#include <string.h>

#define FILE_BYTES_MAX 256U
#define MARGIN BK_LARGE_MARGIN_BYTES

static bk_large_question ask(uint32_t from, uint32_t to, uint32_t file_bytes) {
    return (bk_large_question){
        .from = from,
        .to = to,
        .read_from = from < MARGIN ? 0 : from - MARGIN,
        .read_to = to + MARGIN > file_bytes ? file_bytes : to + MARGIN,
        .is_end_settled = to == file_bytes,
    };
}

static bk_large_counted count(const char *file, uint32_t from, uint32_t to) {
    const bk_large_question question = ask(from, to, (uint32_t)strlen(file));
    return bk_large_count(&question, (const uint8_t *)&file[question.read_from]);
}

static void a_cut_goes_after_the_letter(void) {
    // Every place inside of a letter goes to its end, and the page before ends there too.
    const char *file = "a\xF0\x9F\x98\x80z";
    for (uint32_t cut = 2; cut < 5; cut += 1) {
        TEST_CHECK(count(file, 0, cut).to == 5);
        TEST_CHECK(count(file, cut, 6).from == 5);
        TEST_CHECK((count(file, cut, 6).flags & BK_LARGE_INVALID) == 0);
    }
    TEST_CHECK(count(file, 1, 6).from == 1);
    TEST_CHECK(count(file, 5, 6).from == 5);
}

static void a_cut_goes_after_the_line_break(void) {
    TEST_CHECK(count("ab\r\ncd", 0, 3).to == 4);
    TEST_CHECK(count("ab\r\ncd", 3, 6).from == 4);
    TEST_CHECK(count("ab\r\ncd", 2, 6).from == 2);
    TEST_CHECK((count("ab\r\ncd", 3, 6).flags & BK_LARGE_AFTER_CR) == 0);
    TEST_CHECK((count("ab\rcd", 3, 5).flags & BK_LARGE_AFTER_CR) != 0);
}

static void a_mark_is_not_of_the_first_page(void) {
    TEST_CHECK(count("\xEF\xBB\xBFxyz", 0, 6).from == 3);
    TEST_CHECK(count("\xEF\xBB\xBFxyz\xEF\xBB\xBF", 6, 9).from == 6);
    TEST_CHECK(count("\xEF\xBB", 0, 2).from == 0);
}

static void bytes_that_are_no_letter_stay(void) {
    // Five tails in a row: there is no letter to go to the end of.
    const char *file = "\x80\x80\x80\x80\x80\x80";
    TEST_CHECK(count(file, 3, 6).from == 3);
    TEST_CHECK((count(file, 3, 6).flags & BK_LARGE_INVALID) != 0);
}

static void a_letter_without_its_end_is_not_cut(void) {
    // It is one U+FFFD in a document, and in two pages it would be two.
    const char *file = "a\xF0\x9F\x98z\xE2\x82z";
    TEST_CHECK(count(file, 0, 2).to == 4);
    TEST_CHECK(count(file, 2, 8).from == 4);
    TEST_CHECK(count(file, 3, 8).from == 4);
    TEST_CHECK(count(file, 4, 8).from == 4);
    TEST_CHECK(count(file, 6, 8).from == 7);
    // At the end of the file too. A byte that cannot follow is of the next one.
    TEST_CHECK(count("abc\xF0\x9F", 4, 5).from == 5);
    TEST_CHECK(count("abc\xE0\x80", 4, 5).from == 4);
}

static void lines_have_a_kind(void) {
    const uint32_t kinds = BK_LARGE_PAIRS | BK_LARGE_MIXED | BK_LARGE_MOST_PAIRS;
    static const struct {
        const char *file;
        uint32_t breaks;
        uint32_t kind;
    } all[] = {
        {"abc", 0, 0},
        {"a\nb\n", 2, 0},
        {"a\r\nb\r\n", 2, BK_LARGE_PAIRS | BK_LARGE_MOST_PAIRS},
        {"a\r\nb\n", 2, BK_LARGE_MIXED},
        {"a\r\nb\nc\r\n", 3, BK_LARGE_MIXED | BK_LARGE_MOST_PAIRS},
        {"a\rb\r\r\n", 3, BK_LARGE_MIXED},
        {"\r", 1, BK_LARGE_MIXED},
    };
    for (uint32_t index = 0; index < sizeof(all) / sizeof(all[0]); index += 1) {
        const bk_large_counted counted = count(
            all[index].file, 0, (uint32_t)strlen(all[index].file));
        TEST_CHECK(counted.breaks == all[index].breaks);
        TEST_CHECK((counted.flags & kinds) == all[index].kind);
    }
}

static void the_sum_sees_a_change(void) {
    static uint8_t bytes[FILE_BYTES_MAX];
    test_random random = {.state = 3};
    for (uint32_t index = 0; index < FILE_BYTES_MAX; index += 1) {
        bytes[index] = (uint8_t)('a' + (test_random_next(&random) % 26U));
    }
    const bk_large_question question = {.to = FILE_BYTES_MAX,
        .read_to = FILE_BYTES_MAX,
        .is_settled = true,
        .is_end_settled = true};
    const uint32_t before = bk_large_count(&question, bytes).sum;
    TEST_CHECK(before != 0);
    for (uint32_t index = 0; index < FILE_BYTES_MAX; index += 1) {
        bytes[index] ^= 1U;
        TEST_CHECK(bk_large_count(&question, bytes).sum != before);
        bytes[index] ^= 1U;
    }
    // Two that change their places have the same bytes, and not the same sum.
    const uint8_t first = bytes[0];
    bytes[0] = bytes[64];
    bytes[64] = first;
    TEST_CHECK(bytes[0] == first || bk_large_count(&question, bytes).sum != before);
}

static void the_text_has_one_kind_of_break(void) {
    static uint8_t text[FILE_BYTES_MAX];
    static const char raw[] = "a\r\nb\rc\xE2\x82"
                              "d\xFF\xC3\xB1\n";
    static const char expected[] = "a\nb\nc\xEF\xBF\xBD"
                                   "d\xEF\xBF\xBD\xC3\xB1\n";
    const uint32_t raw_bytes = sizeof(raw) - 1U;
    const bk_large_walked all = {.raw = UINT32_MAX, .text = UINT32_MAX};
    const bk_large_walked end = bk_large_text_write((const uint8_t *)raw, raw_bytes, all, text);
    TEST_CHECK(end.raw == raw_bytes);
    TEST_CHECK(end.text == sizeof(expected) - 1U);
    TEST_CHECK(memcmp(text, expected, end.text) == 0);
    // Going to each place of one of them gives the place of the other one, and going back does too.
    for (uint32_t at = 0; at <= raw_bytes; at += 1) {
        const bk_large_walked there = bk_large_text_write((const uint8_t *)raw, raw_bytes,
            (bk_large_walked){.raw = at, .text = UINT32_MAX}, NULL);
        const bk_large_walked back = bk_large_text_write((const uint8_t *)raw, raw_bytes,
            (bk_large_walked){.raw = UINT32_MAX, .text = there.text}, NULL);
        TEST_CHECK(there.raw >= at);
        TEST_CHECK(back.raw == there.raw && back.text == there.text);
    }
}

// Any file cut anywhere: the pages follow one another, and their lines are the ones of the file.
static void pages_join_as_the_whole(void) {
    static const char *const pieces[] = {
        "a", "\r", "\n", "\r\n", "\xC3\xB1", "\xE2\x82\xAC", "\xF0\x9F\x98\x80", "\x80", "\xE2"};
    static char file[FILE_BYTES_MAX];
    for (uint32_t seed = 1; seed <= 4000; seed += 1) {
        test_random random = {.state = seed};
        file[0] = '\0';
        for (uint32_t index = 0; index < 40; index += 1) {
            test_text_add(file, sizeof(file), pieces[test_random_next(&random) % 9U]);
        }
        const uint32_t size = (uint32_t)strlen(file);
        const uint32_t page = 5U + (test_random_next(&random) % 20U);
        const uint32_t whole = count(file, 0, size).breaks;
        uint32_t breaks = 0;
        uint64_t end = 0;
        for (uint32_t from = 0; from < size; from += page) {
            const uint32_t to = from + page > size ? size : from + page;
            const bk_large_counted counted = count(file, from, to);
            TEST_CHECK(counted.from == end);
            end = counted.to;
            breaks += counted.breaks;
        }
        TEST_CHECK(end == size);
        TEST_CHECK(breaks == whole);
    }
}

int main(void) {
    static const test_case cases[] = {
        TEST_CASE(a_cut_goes_after_the_letter),
        TEST_CASE(a_cut_goes_after_the_line_break),
        TEST_CASE(a_mark_is_not_of_the_first_page),
        TEST_CASE(bytes_that_are_no_letter_stay),
        TEST_CASE(a_letter_without_its_end_is_not_cut),
        TEST_CASE(lines_have_a_kind),
        TEST_CASE(the_sum_sees_a_change),
        TEST_CASE(the_text_has_one_kind_of_break),
        TEST_CASE(pages_join_as_the_whole),
    };
    return test_run(cases, sizeof(cases) / sizeof(cases[0]));
}

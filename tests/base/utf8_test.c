#include "base/utf8.h"

#include "test.h"

#include <stdbool.h>
#include <stddef.h>
#include <stdint.h>
#include <string.h>

#define TEXT_BYTES_MAX 400U

// Letters of every size, and the first and the last one of each.
static const char *const letters[] = {"a", "\n", "\x7F", "\xC2\x80", "\xC3\xB1", "\xDF\xBF",
    "\xE0\xA0\x80", "\xE4\xBD\xA0", "\xED\x9F\xBF", "\xEE\x80\x80", "\xEF\xBF\xBF",
    "\xF0\x90\x80\x80", "\xF0\x9F\x98\x80", "\xF4\x8F\xBF\xBF"};

// Written with the code points and not with the bytes, so it shares nothing with the other one.
static bool simple_is_valid(const uint8_t *text, uint32_t size) {
    uint32_t at = 0;
    while (at < size) {
        const uint32_t first = text[at];
        uint32_t tails = 0;
        uint32_t least = 0;
        uint32_t point = first;
        if (first >= 0x80) {
            if ((first & 0xE0U) == 0xC0U) {
                tails = 1;
                least = 0x80;
                point = first & 0x1FU;
            } else if ((first & 0xF0U) == 0xE0U) {
                tails = 2;
                least = 0x800;
                point = first & 0x0FU;
            } else if ((first & 0xF8U) == 0xF0U) {
                tails = 3;
                least = 0x10000;
                point = first & 0x07U;
            } else {
                return false;
            }
        }
        if (tails >= size - at) return false;
        for (uint32_t tail = 1; tail <= tails; tail += 1) {
            if ((text[at + tail] & 0xC0U) != 0x80U) return false;
            point = (point * 64U) + (text[at + tail] & 0x3FU);
        }
        if (point < least || point > 0x10FFFF) return false;
        if (point >= 0xD800 && point <= 0xDFFF) return false;
        at += tails + 1U;
    }
    return true;
}

static bk_utf8_counts simple_count(const uint8_t *text, uint32_t size) {
    bk_utf8_counts counts = {0, 0, 0};
    for (uint32_t at = 0; at < size; at += 1) {
        if (text[at] == '\n') counts.breaks += 1;
        if (text[at] < 0x80 || text[at] >= 0xC0) counts.points += 1;
        if (text[at] < 0x80 || text[at] >= 0xC0) counts.units += 1;
        if (text[at] >= 0xF0) counts.units += 1;
    }
    return counts;
}

static uint32_t random_text(test_random *random, uint8_t *text) {
    const uint32_t size_max = test_random_next(random) % (TEXT_BYTES_MAX - 4U);
    const uint32_t plain = test_random_next(random) % 10U;
    uint32_t size = 0;
    while (size < size_max) {
        const bool is_plain = test_random_next(random) % 10U < plain;
        const size_t index = test_random_next(random) % (sizeof(letters) / sizeof(letters[0]));
        const char *letter = is_plain ? "x" : letters[index];
        for (; *letter != '\0'; letter += 1) {
            text[size] = (uint8_t)*letter;
            size += 1;
        }
    }
    return size;
}

static void counting_equals_the_simple_version(void) {
    static uint8_t text[70000];
    test_random random = {.state = 1};
    for (uint32_t index = 0; index < sizeof(text); index += 1) {
        text[index] = test_random_next(&random) % 3U == 0 ? (uint8_t)'\n' : (uint8_t)0xF0;
    }
    for (uint32_t round = 0; round < 500; round += 1) {
        const uint32_t start = test_random_next(&random) % 64U;
        const uint32_t size = test_random_next(&random) % (round < 490 ? 600U : 69000U);
        const bk_utf8_counts found = bk_utf8_count(&text[start], size);
        const bk_utf8_counts expected = simple_count(&text[start], size);
        TEST_CHECK(found.breaks == expected.breaks);
        TEST_CHECK(found.points == expected.points);
        TEST_CHECK(found.units == expected.units);
    }
}

static void validity_equals_the_simple_version(void) {
    test_random random = {.state = 2};
    uint32_t valid_count = 0;
    for (uint32_t round = 0; round < 60000; round += 1) {
        uint8_t text[TEXT_BYTES_MAX];
        uint32_t size = random_text(&random, text);
        TEST_CHECK(bk_utf8_is_valid(text, size));
        if (size == 0) continue;
        // One byte changes for another that is near the limits, or the text is cut.
        static const uint8_t edges[] = {0x00, 0x7F, 0x80, 0x8F, 0x90, 0x9F, 0xA0, 0xBF, 0xC0, 0xC1,
            0xC2, 0xDF, 0xE0, 0xED, 0xEF, 0xF0, 0xF4, 0xF5, 0xF8, 0xFF};
        text[test_random_next(&random) % size] = edges[test_random_next(&random) % sizeof(edges)];
        size -= test_random_next(&random) % 3U == 0 ? 1U : 0U;
        const bool expected = simple_is_valid(text, size);
        TEST_CHECK(bk_utf8_is_valid(text, size) == expected);
        valid_count += expected ? 1U : 0U;
    }
    // If it was always one of them, this test would say nothing.
    TEST_CHECK(valid_count > 6000);
    TEST_CHECK(valid_count < 54000);
}

// Every start of four bytes whose first two are anything, in the middle of plain text.
static void every_pair_of_bytes_is_judged_well(void) {
    static const uint8_t thirds[] = {'a', 0x80, 0xBF, 0xC2};
    for (uint32_t pair = 0; pair < 65536; pair += 1) {
        for (uint32_t third = 0; third < 16; third += 1) {
            uint8_t text[48];
            (void)memset(text, 'x', sizeof(text));
            text[14] = (uint8_t)(pair >> 8U);
            text[15] = (uint8_t)pair;
            text[16] = thirds[third / 4U];
            text[17] = thirds[third % 4U];
            TEST_CHECK(bk_utf8_is_valid(text, 48) == simple_is_valid(text, 48));
        }
    }
}

static void a_letter_gives_its_point(void) {
    TEST_CHECK(bk_utf8_point((const uint8_t *)"a\0\0\0") == 'a');
    TEST_CHECK(bk_utf8_point((const uint8_t *)"\xC3\xB1\0\0") == 0xF1);
    TEST_CHECK(bk_utf8_point((const uint8_t *)"\xE4\xBD\xA0\0") == 0x4F60);
    TEST_CHECK(bk_utf8_point((const uint8_t *)"\xF0\x9F\x98\x80") == 0x1F600);
    TEST_CHECK(bk_utf8_letter_bytes((const uint8_t *)"\xF0\x9F\x98\x80", 3) == 0);
}

// The examples of "U+FFFD Substitution of Maximal Subparts", in chapter 3 of Unicode.
static void every_letter_is_written_as_it_is_read(void) {
    for (uint32_t point = 0; point <= 0x10FFFFU; point += 1) {
        uint8_t letter[BK_UTF8_LETTER_BYTES_MAX] = {0};
        const uint32_t size_bytes = bk_utf8_write(point, letter);
        TEST_CHECK(size_bytes == bk_utf8_point_bytes(point));
        const bool is_half = point >= 0xD800U && point <= 0xDFFFU;
        TEST_CHECK(bk_utf8_letter_bytes(letter, size_bytes) == (is_half ? 0 : size_bytes));
        if (!is_half) TEST_CHECK(bk_utf8_point(letter) == point);
    }
}

static void a_bad_letter_is_as_long_as_its_good_start(void) {
    static const struct {
        const char *text;
        uint32_t size_bytes;
        uint32_t expected;
    } samples[] = {
        {"\x80", 1, 1},
        {"\xC0\xAF", 2, 1},
        {"\xC3", 1, 1},
        {"\xC3z", 2, 1},
        {"\xE0\x80\xBF", 3, 1},
        {"\xE1\x80z", 3, 2},
        {"\xE1\x80", 2, 2},
        {"\xED\xA0\x80", 3, 1},
        {"\xF0\x80\x80\x41", 4, 1},
        {"\xF0\x91\x92z", 4, 3},
        {"\xF0\x91\x92", 3, 3},
        {"\xF1\xBF", 2, 2},
        {"\xF4\x91\x92\x93", 4, 1},
        {"\xF4\x8F\xBF", 3, 3},
        {"\xFF", 1, 1},
    };
    for (uint32_t index = 0; index < sizeof(samples) / sizeof(samples[0]); index += 1) {
        const uint8_t *text = (const uint8_t *)samples[index].text;
        TEST_CHECK(bk_utf8_error_bytes(text, samples[index].size_bytes) == samples[index].expected);
    }
}

static void error_in_a_good_letter(void) {
    (void)bk_utf8_error_bytes((const uint8_t *)"a", 1);
}

static void a_byte_is_found_in_any_place(void) {
    uint8_t text[80];
    (void)memset(text, 'x', sizeof(text));
    TEST_CHECK(bk_utf8_find_byte(text, sizeof(text), '\r') == sizeof(text));
    for (uint32_t at = 0; at < sizeof(text); at += 1) {
        text[at] = '\r';
        TEST_CHECK(bk_utf8_find_byte(text, sizeof(text), '\r') == at);
        TEST_CHECK(bk_utf8_find_byte(text, at, '\r') == at);
        text[at] = 'x';
    }
}

// Every byte in every place, with every lowest letter that somebody uses, and cut at any size.
static void plain_letters_end_at_any_other(void) {
    static const uint8_t lowests[] = {' ', '!', 'x'};
    uint8_t text[52];
    for (uint32_t round = 0; round < sizeof(lowests); round += 1) {
        const uint8_t lowest = lowests[round];
        for (uint32_t byte = 0; byte < 256; byte += 1) {
            const bool is_plain = byte >= lowest && byte <= '~';
            for (uint32_t at = 0; at < sizeof(text); at += 1) {
                (void)memset(text, at % 2U == 0 ? '~' : lowest, sizeof(text));
                text[at] = (uint8_t)byte;
                const uint32_t expected = is_plain ? sizeof(text) : at;
                TEST_CHECK(bk_utf8_plain_bytes(text, sizeof(text), lowest) == expected);
                TEST_CHECK(bk_utf8_plain_bytes(text, at, lowest) == at);
            }
        }
    }
    TEST_CHECK(bk_utf8_plain_bytes(NULL, 0, ' ') == 0);
}

// What Unicode writes from right to left is in these ranges, and so is what turns other letters.
static bool may_turn(uint32_t point) {
    return (point >= 0x580U && point < 0x1000U) || (point >= 0x2000U && point < 0x3000U) ||
           point >= 0xF000U;
}

static void letters_that_turn_none(void) {
    uint8_t text[56];
    for (uint32_t point = 0x20; point < 0x110000U; point += point < 0x3100U ? 1U : 97U) {
        if (point >= 0xD800U && point < 0xE000U) continue;
        const uint32_t at = point % 50U;
        (void)memset(text, 'x', sizeof(text));
        const uint32_t bytes = bk_utf8_write(point, &text[at]);
        const uint32_t expected = may_turn(point) ? at : sizeof(text);
        TEST_CHECK(bk_utf8_forward_bytes(text, sizeof(text)) == expected);
        const uint32_t cut = at + bytes;
        TEST_CHECK(bk_utf8_forward_bytes(text, cut) == (may_turn(point) ? at : cut));
        TEST_CHECK(bk_utf8_forward_bytes(text, at) == at);
    }
    TEST_CHECK(bk_utf8_forward_bytes(NULL, 0) == 0);
}

static void point_of_half_a_letter(void) {
    (void)bk_utf8_point((const uint8_t *)"\x80\x80\x80\x80");
}

static void misuse_stops_the_program(void) {
    TEST_CHECK_ASSERTS(point_of_half_a_letter, "size_bytes > 0");
    TEST_CHECK_ASSERTS(error_in_a_good_letter, "== 0");
}

int main(void) {
    static const test_case cases[] = {
        TEST_CASE(counting_equals_the_simple_version),
        TEST_CASE(validity_equals_the_simple_version),
        TEST_CASE(every_pair_of_bytes_is_judged_well),
        TEST_CASE(a_letter_gives_its_point),
        TEST_CASE(every_letter_is_written_as_it_is_read),
        TEST_CASE(a_bad_letter_is_as_long_as_its_good_start),
        TEST_CASE(a_byte_is_found_in_any_place),
        TEST_CASE(plain_letters_end_at_any_other),
        TEST_CASE(letters_that_turn_none),
        TEST_CASE(misuse_stops_the_program),
    };
    return test_run(cases, sizeof(cases) / sizeof(cases[0]));
}

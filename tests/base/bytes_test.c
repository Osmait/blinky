#include "base/bytes.h"

#include "test.h"

#include <stdbool.h>
#include <stdint.h>
#include <string.h>

#define TEXT_BYTES 300U

// Both bytes in every place, with every size, and with bytes that only have one of them.
static void every_place_is_found(void) {
    static uint8_t text[TEXT_BYTES];
    for (uint32_t distance = 0; distance < 70; distance += 23) {
        const bk_byte_pair pair = {.distance = distance, .ways = 1, .first = {'a'}, .last = {'b'}};
        for (uint32_t place = 0; place + distance < TEXT_BYTES; place += 1) {
            (void)memset(text, 'a', sizeof(text));
            text[place + distance] = 'b';
            if (distance == 0) continue;
            const uint32_t count = TEXT_BYTES - distance;
            TEST_CHECK(bk_bytes_find_pair(text, count, &pair) == place);
            // It does not look after the last place.
            TEST_CHECK(bk_bytes_find_pair(text, place, &pair) == place);
            text[place] = 'c';
            TEST_CHECK(bk_bytes_find_pair(text, count, &pair) == count);
        }
    }
}

static void the_first_bit_is_the_lowest_one(void) {
    for (uint32_t place = 0; place < 64; place += 1) {
        const uint64_t only = 1ULL << place;
        TEST_CHECK(bk_bits_first(only) == place);
        TEST_CHECK(bk_bits_first(only | 1ULL << 63U) == place);
        TEST_CHECK(bk_bits_first(UINT64_MAX << place) == place);
    }
}

static void one_byte_is_also_a_pair(void) {
    static uint8_t text[TEXT_BYTES];
    const bk_byte_pair pair = {.distance = 0, .ways = 1, .first = {0xF0}, .last = {0xF0}};
    for (uint32_t place = 0; place < TEXT_BYTES; place += 1) {
        (void)memset(text, 0, sizeof(text));
        text[place] = 0xF0;
        TEST_CHECK(bk_bytes_find_pair(text, TEXT_BYTES, &pair) == place);
    }
    TEST_CHECK(bk_bytes_find_pair(text, 0, &pair) == 0);
}

// Any byte of the first group, and any of the last one, also when some are repeated.
static void each_byte_may_be_one_of_a_few(void) {
    static uint8_t text[TEXT_BYTES];
    for (uint32_t ways = 2; ways <= BK_BYTE_WAYS_MAX; ways *= 2) {
        const bk_byte_pair pair = {.distance = 5,
            .ways = ways,
            .first = {'a', 'A', 0xAA, 'a'},
            .last = {'b', 'b', 'B', 0xBB}};
        for (uint32_t place = 0; place + 5U < TEXT_BYTES; place += 7) {
            for (uint32_t way = 0; way < ways * ways; way += 1) {
                (void)memset(text, pair.first[way % ways], sizeof(text));
                text[place + 5U] = pair.last[way / ways];
                const uint32_t found = bk_bytes_find_pair(text, TEXT_BYTES - 5U, &pair);
                TEST_CHECK(found == place);
                text[place] = 'c';
                TEST_CHECK(bk_bytes_find_pair(text, TEXT_BYTES - 5U, &pair) == TEXT_BYTES - 5U);
            }
        }
    }
}

// The list, and not the same comparisons again.
static void the_letters_of_a_word(void) {
    static const char small[] = "abcdefghijklmnopqrstuvwxyz";
    static const char capital[] = "ABCDEFGHIJKLMNOPQRSTUVWXYZ";
    bool is_word[256] = {['_'] = true};
    uint8_t lower[256];
    for (uint32_t byte = 0; byte < 256; byte += 1) lower[byte] = (uint8_t)byte;
    for (uint32_t index = 0; index < 26; index += 1) {
        is_word[(uint8_t)small[index]] = true;
        is_word[(uint8_t)capital[index]] = true;
        lower[(uint8_t)capital[index]] = (uint8_t)small[index];
    }
    for (uint32_t digit = '0'; digit <= '9'; digit += 1) is_word[digit] = true;
    for (uint32_t byte = 0; byte < 256; byte += 1) {
        TEST_CHECK(bk_byte_is_word(byte) == is_word[byte]);
        TEST_CHECK(bk_byte_lower((uint8_t)byte) == lower[byte]);
    }
    // Letters whose last byte would be one, and the ones that only `u` adds.
    TEST_CHECK(!bk_byte_is_word(0x161) && !bk_byte_is_word(0x10061));
    TEST_CHECK(!bk_byte_is_word(0x17F) && !bk_byte_is_word(0x212A));
}

static void a_hexadecimal_digit_has_a_value(void) {
    static const char small[] = "0123456789abcdef";
    static const char large[] = "0123456789ABCDEF";
    uint32_t count = 0;
    for (uint32_t byte = 0; byte < 256U; byte += 1) {
        uint32_t expected = BK_BYTE_NOT_HEX;
        for (uint32_t value = 0; value < 16U; value += 1) {
            if (byte == (uint8_t)small[value] || byte == (uint8_t)large[value]) expected = value;
        }
        TEST_CHECK(bk_byte_hex((uint8_t)byte) == expected);
        count += expected == BK_BYTE_NOT_HEX ? 0U : 1U;
    }
    TEST_CHECK(count == 22U);
}

static void look_in_nothing(void) {
    const bk_byte_pair pair = {.distance = 0, .ways = 1, .first = {'a'}, .last = {'a'}};
    (void)bk_bytes_find_pair(0, 1, &pair);
}

static void misuse_stops_the_program(void) {
    TEST_CHECK_ASSERTS(look_in_nothing, "text != NULL");
}

int main(void) {
    static const test_case cases[] = {
        TEST_CASE(every_place_is_found),
        TEST_CASE(the_first_bit_is_the_lowest_one),
        TEST_CASE(one_byte_is_also_a_pair),
        TEST_CASE(each_byte_may_be_one_of_a_few),
        TEST_CASE(the_letters_of_a_word),
        TEST_CASE(a_hexadecimal_digit_has_a_value),
        TEST_CASE(misuse_stops_the_program),
    };
    return test_run(cases, sizeof(cases) / sizeof(cases[0]));
}

#include "base/bytes.h"

#include "test.h"

#include <stdint.h>
#include <string.h>

#define TEXT_BYTES 300U

// Both bytes in every place, with every size, and with bytes that only have one of them.
static void every_place_is_found(void) {
    static uint8_t text[TEXT_BYTES];
    for (uint32_t distance = 0; distance < 70; distance += 23) {
        const blk_byte_pair pair = {.distance = distance, .first = 'a', .last = 'b'};
        for (uint32_t place = 0; place + distance < TEXT_BYTES; place += 1) {
            (void)memset(text, 'a', sizeof(text));
            text[place + distance] = 'b';
            if (distance == 0) continue;
            const uint32_t count = TEXT_BYTES - distance;
            TEST_CHECK(blk_bytes_find_pair(text, count, &pair) == place);
            // It does not look after the last place.
            TEST_CHECK(blk_bytes_find_pair(text, place, &pair) == place);
            text[place] = 'c';
            TEST_CHECK(blk_bytes_find_pair(text, count, &pair) == count);
        }
    }
}

static void one_byte_is_also_a_pair(void) {
    static uint8_t text[TEXT_BYTES];
    const blk_byte_pair pair = {.distance = 0, .first = 0xF0, .last = 0xF0};
    for (uint32_t place = 0; place < TEXT_BYTES; place += 1) {
        (void)memset(text, 0, sizeof(text));
        text[place] = 0xF0;
        TEST_CHECK(blk_bytes_find_pair(text, TEXT_BYTES, &pair) == place);
    }
    TEST_CHECK(blk_bytes_find_pair(text, 0, &pair) == 0);
}

static void look_in_nothing(void) {
    const blk_byte_pair pair = {.distance = 0, .first = 'a', .last = 'a'};
    (void)blk_bytes_find_pair(0, 1, &pair);
}

static void misuse_stops_the_program(void) {
    TEST_CHECK_ASSERTS(look_in_nothing, "text != NULL");
}

int main(void) {
    static const test_case cases[] = {
        TEST_CASE(every_place_is_found),
        TEST_CASE(one_byte_is_also_a_pair),
        TEST_CASE(misuse_stops_the_program),
    };
    return test_run(cases, sizeof(cases) / sizeof(cases[0]));
}

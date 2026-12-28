// No message ends the program, whatever its bytes. The fuzzer does the same for longer.
#include "together/any_message.h"

#include "test.h"

#include <stdbool.h>
#include <stdint.h>

#define DATA_BYTES 600U
// In the first byte of a message: its form is good, and only its numbers are any ones.
#define ANY_GOOD_FORM 12U

// The bytes that say something: small numbers, the ends of a number, and letters.
static uint8_t byte_of(test_random *random, bool is_any) {
    static const uint8_t often[] = {
        0, 0, 1, 1, 1, 2, 2, 3, 4, 5, 8, 9, 10, 0x7F, 0x80, 0x80, 0xFF, 'a', '\n', 0xC3, 0xA9};
    const uint32_t number = test_random_next(random);
    if (is_any || number % 16U == 0) return (uint8_t)(number >> 8U);
    return often[(number >> 8U) % sizeof(often)];
}

// The same byte again and again, up to the end of the message.
static void test_one_byte_all_the_time(void) {
    uint8_t data[2U + 64U];
    const test_part part = test_part_asked();
    for (uint32_t first = 0; first < 16; first += 1) {
        for (uint32_t byte = part.at; byte < 256; byte += part.count) {
            for (uint32_t size = 0; size < 64; size += 21) {
                data[0] = (uint8_t)first;
                data[1] = (uint8_t)size;
                for (uint32_t at = 0; at < size; at += 1) data[2U + at] = (uint8_t)byte;
                any_message_run(data, 2U + size);
            }
        }
    }
}

static void test_bytes_that_say_something(void) {
    uint8_t data[DATA_BYTES];
    const test_part part = test_part_asked();
    test_random random = {.state = 11U + part.at};
    for (uint32_t round = 0; round < 1200U / part.count; round += 1) {
        uint32_t at = 0;
        while (at < DATA_BYTES) {
            uint32_t size = 1U + (test_random_next(&random) % 40U);
            data[at] = (uint8_t)test_random_next(&random);
            if (round % 3U > 0) data[at] |= ANY_GOOD_FORM;
            at += 1;
            if (at < DATA_BYTES) data[at] = (uint8_t)size;
            at += 1;
            for (; size > 0 && at < DATA_BYTES; size -= 1) {
                data[at] = byte_of(&random, round % 2U == 0);
                at += 1;
            }
        }
        any_message_run(data, DATA_BYTES);
    }
}

int main(void) {
    static const test_case cases[] = {
        TEST_CASE(test_one_byte_all_the_time),
        TEST_CASE(test_bytes_that_say_something),
    };
    return test_run(cases, sizeof(cases) / sizeof(cases[0]));
}

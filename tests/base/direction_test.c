#include "base/direction.h"

#include "test.h"

#include <stdbool.h>
#include <stdint.h>

static void letters_of_some_alphabets(void) {
    static const uint32_t right[] = {0x05BE, 0x05D0, 0x05E9, 0x05F4, 0x0627, 0x064A, 0x0710, 0x07C0,
        0x200F, 0xFB1D, 0xFEFC, 0x10800, 0x1091B, 0x10FF6, 0x1E900, 0x1EEBB};
    static const uint32_t left[] = {0, 'a', '"', 0xF1, 0x03B1, 0x05BF, 0x05D0 - 1, 0x05F5, 0x064B,
        0x0660, 0x0711, 0x200E, 0x6F22, 0xFB1E, 0xFEFD, 0x1091C, 0x10FF7, 0x1F600, 0x1EEBC,
        0x10FFFF};
    for (uint32_t index = 0; index < sizeof(right) / sizeof(right[0]); index += 1) {
        TEST_CHECK(bk_direction_is_right_to_left(right[index]));
    }
    for (uint32_t index = 0; index < sizeof(left) / sizeof(left[0]); index += 1) {
        TEST_CHECK(!bk_direction_is_right_to_left(left[index]));
    }
}

// How many letters the pattern of Monaco takes.
static void as_many_as_in_monaco(void) {
    uint32_t count = 0;
    for (uint32_t point = 0; point <= 0x10FFFFU; point += 1) {
        if (bk_direction_is_right_to_left(point)) count += 1;
    }
    TEST_CHECK(count == 4677U);
}

int main(void) {
    static const test_case cases[] = {
        TEST_CASE(letters_of_some_alphabets),
        TEST_CASE(as_many_as_in_monaco),
    };
    return test_run(cases, sizeof(cases) / sizeof(cases[0]));
}

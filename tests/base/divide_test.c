#include "base/divide.h"

#include "test.h"

#include <stdint.h>

static void divide_check(uint64_t number, uint64_t by) {
    const bk_divided divided = bk_divide(number, by);
    TEST_CHECK(divided.whole == number / by);
    TEST_CHECK(divided.rest == number % by);
}

static void the_edges(void) {
    static const uint64_t numbers[] = {0, 1, 2, UINT32_MAX - 1U, UINT32_MAX,
        (uint64_t)UINT32_MAX + 1U, INT64_MAX, (uint64_t)INT64_MAX + 1U, UINT64_MAX};
    for (uint32_t number = 0; number < 9; number += 1) {
        for (uint32_t by = 1; by < 7; by += 1) divide_check(numbers[number], numbers[by]);
    }
}

// Of any length.
static uint64_t any_number(test_random *random) {
    const uint64_t high = test_random_next(random);
    const uint64_t low = test_random_next(random);
    return ((high << 32U) | low) >> (test_random_next(random) % 64U);
}

static void any_numbers(void) {
    test_random random = {.state = 11};
    for (uint32_t turn = 0; turn < 200000; turn += 1) {
        const uint64_t number = any_number(&random);
        const uint64_t by = any_number(&random) >> 1U;
        divide_check(number, by > 0 ? by : 1U);
    }
}

static void by_zero(void) {
    (void)bk_divide(1, 0);
}

static void misuse_stops_the_program(void) {
    TEST_CHECK_ASSERTS(by_zero, "by > 0");
}

int main(void) {
    static const test_case cases[] = {
        TEST_CASE(the_edges),
        TEST_CASE(any_numbers),
        TEST_CASE(misuse_stops_the_program),
    };
    return test_run(cases, sizeof(cases) / sizeof(cases[0]));
}

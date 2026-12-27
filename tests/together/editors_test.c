// Two people edit at once, each one with an editor. Nothing breaks, what a number of the text says
// is so, and all end with the same text.
#include "together/editors.h"

#include "test.h"

#include <stdint.h>

static void run_random(uint32_t seed, uint32_t size, uint32_t times) {
    static uint8_t data[4096];
    TEST_CHECK(size <= sizeof(data));
    test_random random = {.state = seed};
    for (uint32_t time = 0; time < times; time += 1) {
        for (uint32_t at = 0; at < size; at += 1) data[at] = (uint8_t)test_random_next(&random);
        editors_run(data, size);
    }
}

static void test_short_sessions(void) {
    run_random(1, 100, 300);
}

static void test_long_sessions(void) {
    run_random(2, 1000, 120);
}

int main(void) {
    static const test_case cases[] = {
        TEST_CASE(test_short_sessions),
        TEST_CASE(test_long_sessions),
    };
    return test_run(cases, sizeof(cases) / sizeof(cases[0]));
}

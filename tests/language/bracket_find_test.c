// The questions of the brackets of a document against a slow and simple model, with random edits.
#include "language/bracket_find.h"

#include "language/bracket_model.h"
#include "test.h"

#include <stdint.h>
#include <stdlib.h>

#define BYTES_MAX 4096U

static void run_random(uint64_t seed_first, uint32_t seeds, uint32_t bytes_max) {
    static uint8_t bytes[BYTES_MAX];
    TEST_CHECK(bytes_max <= BYTES_MAX);
    for (uint64_t seed = seed_first; seed < seed_first + seeds; seed += 1) {
        test_random random = {.state = seed};
        const uint32_t count = 50U + (test_random_next(&random) % (bytes_max - 50U));
        for (uint32_t index = 0; index < count; index += 1) {
            bytes[index] = (uint8_t)test_random_next(&random);
        }
        bracket_model_run(bytes, count);
    }
}

static void short_sessions(void) {
    run_random(1, 400, 200);
}

static void long_sessions(void) {
    run_random(100000, 40, BYTES_MAX);
}

// With an argument, so many sessions more from a seed: `bracket_find_test 5000 200000`.
int main(int count, char **arguments) {
    if (count == 3) {
        const uint32_t seeds = (uint32_t)strtoul(arguments[1], NULL, 10);
        run_random(strtoull(arguments[2], NULL, 10), seeds, BYTES_MAX);
        return 0;
    }
    static const test_case cases[] = {
        TEST_CASE(short_sessions),
        TEST_CASE(long_sessions),
    };
    return test_run(cases, sizeof(cases) / sizeof(cases[0]));
}

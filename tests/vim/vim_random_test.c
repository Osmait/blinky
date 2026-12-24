// The model of the fuzzer, with the same keys in every run.
#include "test.h"
#include "vim_random.h"

#include <stdint.h>

#define RUNS 60U
#define KEYS 60U

static void any_keys_keep_the_text_right(void) {
    test_random random = {.state = 22376};
    for (uint32_t run = 0; run < RUNS; run += 1) {
        uint8_t data[KEYS];
        for (uint32_t index = 0; index < KEYS; index += 1) {
            data[index] = (uint8_t)test_random_next(&random);
        }
        vim_random_run(data, KEYS);
    }
}

int main(void) {
    static const test_case cases[] = {TEST_CASE(any_keys_keep_the_text_right)};
    return test_run(cases, sizeof(cases) / sizeof(cases[0]));
}

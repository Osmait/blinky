// The model of the fuzzer, with the same keys in every run.
#include "test.h"
#include "vim_phrases.h"
#include "vim_random.h"

#include <stdint.h>
#include <stdlib.h>

#define RUNS 60U
#define KEYS 60U
#define RUNS_STARVED 96U
#define RUNS_ROWS 30U
#define RUNS_LEAST 400U
#define RUNS_PHRASES 720U
#define RUNS_LATE 300U
#define PARTS_PHRASES 8U
#define PARTS_STARVED 4U // Of the same case, as the ones of the phrases, which are the last ones.

#ifdef VIM_WORLD_WAITS
// Not the late answers: both documents wait there, and a macro without an end takes minutes.
#define CASES_ALONE 4U
#else
#define CASES_ALONE 5U
#endif

#define PARTS (CASES_ALONE + PARTS_STARVED + PARTS_PHRASES)

static uint32_t part_starved = PARTS_STARVED; // All of them.
static uint32_t part_phrases = PARTS_PHRASES;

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

static void a_line_that_does_not_fit_ends_nothing(void) {
    test_random random = {.state = 777774};
    for (uint32_t run = 0; run < RUNS_STARVED; run += 1) {
        uint8_t data[KEYS];
        for (uint32_t index = 0; index < KEYS; index += 1) {
            data[index] = (uint8_t)test_random_next(&random);
        }
        data[0] = (uint8_t)(VIM_RANDOM_STARVED + (run % 4U));
        if (part_starved < PARTS_STARVED && run % PARTS_STARVED != part_starved) continue;
        vim_random_run(data, KEYS);
    }
}

/// Any of the limits of the module is the least one, whatever the others are.
static void the_least_limits_end_nothing(void) {
    test_random random = {.state = 771};
    for (uint32_t run = 0; run < RUNS_LEAST; run += 1) {
        uint8_t data[VIM_RANDOM_PHRASES_BYTES];
        const uint32_t size = vim_random_phrases(&random, data);
        data[0] = (uint8_t)(VIM_RANDOM_LEAST + (run % (VIM_RANDOM_ODD - VIM_RANDOM_LEAST)));
        vim_random_run(data, size);
    }
}

/// The lines take several rows of a small screen, and not all of them are measured.
static void rows_that_are_not_measured_end_nothing(void) {
    test_random random = {.state = 195};
    for (uint32_t run = 0; run < RUNS_ROWS; run += 1) {
        uint8_t data[KEYS];
        for (uint32_t index = 0; index < KEYS; index += 1) {
            data[index] = (uint8_t)test_random_next(&random);
        }
        data[0] = VIM_RANDOM_ROWS;
        vim_random_run(data, KEYS);
    }
}

/// Whole commands, with what the app does in the middle of them.
static void any_phrases_keep_the_text_right(void) {
    test_random random = {.state = 91};
    for (uint32_t run = 0; run < RUNS_PHRASES; run += 1) {
        uint8_t data[VIM_RANDOM_PHRASES_BYTES];
        const uint32_t size = vim_random_phrases(&random, data);
        if (part_phrases < PARTS_PHRASES && run % PARTS_PHRASES != part_phrases) continue;
        vim_random_run(data, size);
    }
}

/// Each word that a phrase may have, in one of them at least.
static void every_part_of_a_phrase_is_typed(void) {
    test_random random = {.state = 92};
    for (uint32_t run = 0; run < VIM_PHRASE_ENTRIES * VIM_RANDOM_EACH; run += 1) {
        uint8_t data[VIM_RANDOM_PHRASES_BYTES];
        const uint32_t size = vim_random_phrases_each(
            &random, run / VIM_RANDOM_EACH, run % VIM_RANDOM_EACH, data);
        const uint32_t part = run / VIM_RANDOM_EACH % PARTS_PHRASES;
        if (part_phrases < PARTS_PHRASES && part != part_phrases) continue;
        vim_random_run(data, size);
    }
}

/// The app answers some keys later.
static void a_late_answer_changes_nothing(void) {
    test_random random = {.state = 780};
    for (uint32_t run = 0; run < RUNS_LATE; run += 1) {
        uint8_t data[KEYS];
        const uint32_t size = 12U + (uint32_t)(test_random_next(&random) % (KEYS - 12U));
        for (uint32_t index = 0; index < size; index += 1) {
            data[index] = (uint8_t)test_random_next(&random);
        }
        data[0] = (uint8_t)(run % VIM_RANDOM_LEAST);
        data[2] = VIM_RANDOM_LATE;
        vim_random_run(data, size);
    }
}

static void what_broke_once_stays_right(void) {
    uint8_t data[VIM_RANDOM_SESSION_BYTES];
    uint32_t sessions = 0;
    uint32_t size = vim_random_session(0, data, sizeof(data));
    while (size > 0) {
        vim_random_run(data, size);
        sessions += 1;
        size = vim_random_session(sessions, data, sizeof(data));
    }
    TEST_CHECK(sessions > 10);
}

/// A number runs one part, so that all of them may run at the same time.
int main(int argc, char **argv) {
    static const test_case cases[] = {TEST_CASE(any_keys_keep_the_text_right),
        TEST_CASE(the_least_limits_end_nothing), TEST_CASE(rows_that_are_not_measured_end_nothing),
        TEST_CASE(what_broke_once_stays_right), TEST_CASE(a_late_answer_changes_nothing),
        TEST_CASE(a_line_that_does_not_fit_ends_nothing),
        TEST_CASE(any_phrases_keep_the_text_right), TEST_CASE(every_part_of_a_phrase_is_typed)};
    if (argc < 2) return test_run(cases, sizeof(cases) / sizeof(cases[0]));
    const uint32_t part = (uint32_t)strtoul(argv[1], NULL, 10);
    TEST_CHECK(part < PARTS);
    if (part < CASES_ALONE) return test_run(&cases[part], 1);
    const uint32_t after = part - CASES_ALONE;
    if (after < PARTS_STARVED) {
        part_starved = after;
        return test_run(&cases[5], 1);
    }
    part_phrases = after - PARTS_STARVED;
    return test_run(&cases[6], 2);
}

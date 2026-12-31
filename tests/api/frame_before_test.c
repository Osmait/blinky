#include "api/frame_before_model.h"

#include "api/header_names.h"
#include "known.h"
#include "test.h"

#include <stdbool.h>
#include <stdint.h>
#include <stdio.h>
#include <string.h>

#define RUNS 4U // Of each pair. The last half of them has more steps before it.
#define STEPS_MAX 3U
#define SEED 788U
#define TRIES 2000U

// Any bytes, and at the end a call that changes something and one that asks.
static void pair_run(uint64_t seed, uint32_t steps, uint32_t change, uint32_t call) {
    TEST_CHECK(steps > 0 && steps <= STEPS_MAX);
    test_random random = {.state = seed};
    uint8_t data[BEFORE_HEAD_BYTES + (STEPS_MAX * BEFORE_STEP_BYTES)];
    const uint32_t last = BEFORE_HEAD_BYTES + ((steps - 1U) * BEFORE_STEP_BYTES);
    const uint32_t bytes = last + BEFORE_STEP_BYTES;
    for (uint32_t at = 0; at < bytes; at += 1)
        data[at] = (uint8_t)(test_random_next(&random) >> 8U);
    data[last + BEFORE_STEP_CHANGE] = (uint8_t)change;
    data[last + BEFORE_STEP_ASKS] = (uint8_t)call;
    frame_before_run(data, bytes);
}

static void every_pair(void) {
    const test_part part = test_part_asked();
    for (uint32_t pair = 0; pair < before_calls_count * before_calls_count; pair += 1) {
        if (pair % part.count != part.at) continue;
        for (uint32_t run = 0; run < RUNS; run += 1) {
            const uint32_t steps = run < RUNS / 2U ? 1U : 1U + (run % STEPS_MAX);
            pair_run(SEED + ((uint64_t)pair * RUNS) + run, steps, pair / before_calls_count,
                pair % before_calls_count);
        }
    }
}

// A call that is always refused would compare nothing.
static void every_call_does_something(void) {
    const test_part part = test_part_asked();
    for (uint32_t call = part.at; call < before_calls_count; call += part.count) {
        for (uint32_t seed = 0; seed < TRIES && before_calls_good[call] == 0; seed += 1) {
            pair_run(seed, STEPS_MAX, seed % before_calls_count, call);
        }
        if (before_calls_good[call] == 0) {
            (void)fprintf(stderr, "%s never did anything\n", before_calls[call].name);
        }
        TEST_CHECK(before_calls_good[call] > 0);
    }
}

static bool is_called(const char *name) {
    for (uint32_t call = 0; call < before_calls_count; call += 1) {
        if (strcmp(before_calls[call].name, name) == 0) return true;
    }
    return false;
}

// Views, editors, and what lives with one of them and may look at its rows.
static bool has_view(const char *type) {
    static const char *const types[] = {"blk_view", "blk_editor", "blk_sticky", "blk_folds",
        "blk_finding", "blk_echoes", "blk_next_edit", "blk_completion", "blk_suggestions"};
    for (uint32_t index = 0; index < sizeof(types) / sizeof(types[0]); index += 1) {
        if (strcmp(types[index], type) == 0) return true;
    }
    return false;
}

// Each function of the header is asked here, or the list says why not.
static void every_call_of_the_header(void) {
    if (test_part_asked().at != 0) return;
    known_read(TEST_SOURCE_FOLDER "/tests/known/frame_before.txt");
    header_call call;
    uint32_t called = 0;
    bool is_right = true;
    for (uint32_t at = 0; header_call_next(&at, &call);) {
        const bool is_here = is_called(call.name);
        if (is_here) called += 1;
        if (is_here || has_view(call.of)) is_right &= known_check(call.name, !is_here);
    }
    TEST_CHECK(is_right);
    TEST_CHECK(called == before_calls_count);
    TEST_CHECK(known_unseen() == 0);
}

int main(void) {
    static const test_case cases[] = {
        TEST_CASE(every_call_of_the_header),
        TEST_CASE(every_call_does_something),
        TEST_CASE(every_pair),
    };
    return test_run(cases, sizeof(cases) / sizeof(cases[0]));
}

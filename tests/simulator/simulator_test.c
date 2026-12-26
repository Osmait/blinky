// Some seeds of the simulator, and what it found before. A seed that fails says the shortest list
// of actions, which goes here with its correction.
#include "simulator/run.h"
#include "simulator/shrink.h"
#include "test.h"

#include <inttypes.h>
#include <stddef.h>
#include <stdint.h>
#include <stdio.h>
#include <string.h>

#define SEEDS_EACH 12U
#define SHRINK_SECONDS 10U

/// What was wrong, and what the failure printed.
static const struct {
    const char *what;
    const char *run;
} found[] = {
    {"all of the first choices",
        "x0 edit:0 undo:0 type:0 vim_keys:0 find:0 find_go:0 complete:0 accept:0 server:0"},
    {"the ruler had the cursors of before an edit of somebody else",
        "x3859a2d0c48f54df edit:9a676f7deb06e3d6 screen:0 history:d3f1b45 screen:0"},
    {"the same, in the last line",
        "xe36e910dc3a70af3 edit:127f03628cb416a0 snapshot:0 type:0 accept:0 vim_click:0 command:0 "
        "paste:392b12bdf1 screen:e30ef"},
    {"a letter over two linked ranges was lost", "x0 vim_click:406 link:857632 type:ef68dc2d695"},
    {"what to format after a paste started inside of a letter",
        "x7ec1b8aad7dc6d69 paste:ad history:0 vim_question:0 vim_line:0 vim_line:f window:0 "
        "vim_line:0 format:0 edit:0 paste:0 history:6 edit:0 vim_insert:0 link:0 edit:0 edit:1db9 "
        "history:6 paste:c5 format:0 signatures:0 undo:0 command:0 complete:0 edit:1b10307ea55df "
        "vim_line:6237960b type:0 format:a format:0 vim_question:0 format:0 vim_line:f6 "
        "paste:6ec312b94f8b5 type:0"},
    {"a click while the count of an insert waits for room",
        "x2387fdde57d8d6c type:8f9c0716 find_go:0 vim_keys:0 link:0 type:65 vim_keys:0 edit:0 "
        "command:0 window:52 vim_keys:0 vim_keys:0 next_edit:0 paste:0 vim_keys:d88391eb5ac15b73 "
        "find:0 room:0 fold:0 sequence:0 vim_keys:0 open:0 sequence:0 command:0 vim_keys:0 "
        "vim_keys:0 vim_click:d05"},
};

static void simulator_found(void) {
    for (size_t index = 0; index < sizeof(found) / sizeof(found[0]); index += 1) {
        static sim_run run;
        TEST_CHECK(sim_run_read(&run, found[index].run));
        TEST_CHECK(sim_run_judge(&run, found[index].what, 0));
    }
}

/// What is written is what was read.
static void simulator_run_written(void) {
    static sim_run other;
    static char text[SIM_RUN_TEXT_BYTES];
    const sim_run run = sim_run_of_seed(1);
    sim_run_write(&run, text, sizeof(text));
    TEST_CHECK(sim_run_read(&other, text));
    TEST_CHECK(other.setup == run.setup && other.steps_count == run.steps_count);
    TEST_CHECK(memcmp(other.steps, run.steps, sizeof(run.steps[0]) * run.steps_count) == 0);
    TEST_CHECK(!sim_run_read(&other, "x1 nothing:1"));
    TEST_CHECK(!sim_run_read(&other, "x1 edit:z"));
}

static void simulator_seeds(uint32_t part) {
    for (uint32_t index = 0; index < SEEDS_EACH; index += 1) {
        const uint64_t seed = 1U + ((uint64_t)part * SEEDS_EACH) + index;
        char name[64];
        (void)snprintf(name, sizeof(name), "seed %" PRIu64, seed);
        const sim_run run = sim_run_of_seed(seed);
        TEST_CHECK(sim_run_judge(&run, name, SHRINK_SECONDS));
    }
}

static void simulator_seeds_1(void) {
    simulator_seeds(0);
}

static void simulator_seeds_2(void) {
    simulator_seeds(1);
}

static void simulator_seeds_3(void) {
    simulator_seeds(2);
}

static void simulator_seeds_4(void) {
    simulator_seeds(3);
}

int main(void) {
    static const test_case cases[] = {
        TEST_CASE(simulator_seeds_1),
        TEST_CASE(simulator_seeds_2),
        TEST_CASE(simulator_seeds_3),
        TEST_CASE(simulator_seeds_4),
        TEST_CASE(simulator_found),
        TEST_CASE(simulator_run_written),
    };
    return test_run(cases, sizeof(cases) / sizeof(cases[0]));
}

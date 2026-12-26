// A run of the simulator: how its app is opened and the actions after it. It comes from a seed,
// from the bytes of a fuzzer, or from the text that a failure prints.
#pragma once

#include "simulator/simulator.h"

#include <stdbool.h>
#include <stddef.h>
#include <stdint.h>

#define SIM_STEPS_MAX 400U

typedef struct sim_run {
    uint64_t setup;
    uint32_t steps_count;
    sim_step steps[SIM_STEPS_MAX];
} sim_run;

sim_run sim_run_of_seed(uint64_t seed);
sim_run sim_run_of_bytes(const uint8_t *bytes, size_t bytes_count);
/// As `sim_run_write` writes it: `x7 edit:1f undo:0`. False if it makes no sense.
bool sim_run_read(sim_run *run, const char *text);
void sim_run_write(const sim_run *run, char *text, size_t text_max);

/// Does all of it, and ends the program if something is not so. `is_said` prints each action, and
/// `before` is called before each one, or it is NULL.
void sim_run_do(const sim_run *run, bool is_said, void (*before)(void));

// Runs the simulator in another process, so that a failure ends only that one, and looks for the
// shortest list of actions that still fails in the same way.
#pragma once

#include "base/seen.h"
#include "simulator/run.h"

#include <stdbool.h>
#include <stdint.h>

#define SIM_REPORT_BYTES 16384U
#define SIM_FAILURE_BYTES 512U
#define SIM_RUN_TEXT_BYTES 16384U

typedef struct sim_failure {
    char what[SIM_FAILURE_BYTES];  // The line that says what was broken. Empty if nothing was.
    char report[SIM_REPORT_BYTES]; // The start of all that it wrote.
} sim_failure;

/// False if it failed.
bool sim_run_try(const sim_run *run, sim_failure *failure);

/// The same, and it also failed if it ended without getting to that situation. Only the builds with
/// AddressSanitizer know where a run gets to, so for another one it did.
bool sim_run_arrive(const sim_run *run, bk_situation situation, sim_failure *failure);

/// Makes it as short as it can in some seconds.
void sim_run_shrink(sim_run *run, const sim_failure *failure, uint32_t seconds);

/// Runs one and, if it fails, prints what was broken and the shortest list of actions.
bool sim_run_judge(const sim_run *run, const char *name, uint32_t shrink_seconds);

/// Runs one that found an error once, which has to get to the place of its correction. What a
/// number does changes when an action learns something, and then it may do something else: it says
/// nothing any more of the error that it is kept for.
bool sim_run_judge_found(const sim_run *run, const char *name, bk_situation situation);

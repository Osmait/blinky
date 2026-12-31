#include "simulator/shrink.h"

#include "base/seen.h"
#include "simulator/run.h"
#include "simulator/simulator.h"
#include "test.h"

#include <signal.h>
#include <stdbool.h>
#include <stddef.h>
#include <stdint.h>
#include <stdio.h>
#include <stdlib.h>
#include <string.h>
#include <sys/time.h>
#include <sys/wait.h>
#include <time.h>
#include <unistd.h>

#define STEP_SECONDS 5 // Of processor, for one action with its checks: a text has 256 KiB at most.
#define WIDTH_BITS 64U

// Running in another process ----------------------------------------------------------------------

/// An action that does not end stops the process.
static void shrink_clock_start(void) {
    const struct itimerval limit = {.it_value = {.tv_sec = STEP_SECONDS}};
    const int started = setitimer(ITIMER_PROF, &limit, NULL);
    TEST_CHECK(started == 0);
}

#ifdef BLK_SEEN
/// What the test got to before this run is not of the run.
static void shrink_seen_start(void) {
    for (uint32_t index = 0; index < BK_SITUATIONS_COUNT; index += 1) {
        atomic_store_explicit(&bk_seen[index], false, memory_order_relaxed);
    }
}

static void shrink_seen_check(bk_situation situation) {
    static const char *const names[] = {
#define SHRINK_NAME(name) #name,
        BK_SITUATIONS(SHRINK_NAME)
#undef SHRINK_NAME
    };
    if (situation == BK_SITUATIONS_COUNT) return;
    if (atomic_load_explicit(&bk_seen[situation], memory_order_relaxed)) return;
    (void)fprintf(
        stderr, "%s:%d: failed: the run gets to %s\n", __FILE__, __LINE__, names[situation]);
    _exit(EXIT_FAILURE);
}
#else
static void shrink_seen_start(void) {
}

static void shrink_seen_check(bk_situation situation) {
    TEST_CHECK(situation <= BK_SITUATIONS_COUNT);
}
#endif

static _Noreturn void shrink_child(const sim_run *run, bk_situation situation, int32_t output) {
    TEST_CHECK(dup2(output, STDERR_FILENO) == STDERR_FILENO);
    TEST_CHECK(close(output) == 0);
    shrink_seen_start();
    sim_run_do(run, false, shrink_clock_start);
    test_seen_save();
    shrink_seen_check(situation);
    _exit(EXIT_SUCCESS);
}

static void shrink_read(int32_t input, sim_failure *failure) {
    size_t size = 0;
    char part[1024];
    for (;;) {
        const ssize_t got = read(input, part, sizeof(part));
        if (got <= 0) break;
        const size_t room = sizeof(failure->report) - 1U - size;
        const size_t kept = (size_t)got < room ? (size_t)got : room;
        (void)memcpy(&failure->report[size], part, kept);
        size += kept;
    }
    failure->report[size] = 0;
}

/// The line that says it: of a check, or of a sanitizer.
static void shrink_name(sim_failure *failure, int status) {
    static const char *const marks[] = {": failed: ", "runtime error: ", "SUMMARY: "};
    for (uint32_t index = 0; index < sizeof(marks) / sizeof(marks[0]); index += 1) {
        const char *found = strstr(failure->report, marks[index]);
        if (found == NULL) continue;
        const char *start = found;
        while (start > failure->report && start[-1] != '\n') start -= 1;
        const size_t bytes = strcspn(start, "\n");
        const size_t kept = bytes < sizeof(failure->what) ? bytes : sizeof(failure->what) - 1U;
        (void)memcpy(failure->what, start, kept);
        failure->what[kept] = 0;
        return;
    }
    const int32_t signal_number = WIFSIGNALED(status) ? WTERMSIG(status) : 0;
    const char *what = signal_number == SIGPROF ? "an action does not end" : "it stopped";
    (void)snprintf(failure->what, sizeof(failure->what), "%s, signal %d", what, signal_number);
}

bool sim_run_arrive(const sim_run *run, bk_situation situation, sim_failure *failure) {
    failure->what[0] = 0;
    failure->report[0] = 0;
    int ends[2];
    (void)fflush(NULL);
    TEST_CHECK(pipe(ends) == 0);
    const pid_t child = fork();
    TEST_CHECK(child >= 0);
    if (child == 0) {
        (void)close(ends[0]);
        shrink_child(run, situation, ends[1]);
    }
    (void)close(ends[1]);
    shrink_read(ends[0], failure);
    (void)close(ends[0]);
    int status = 0;
    TEST_CHECK(waitpid(child, &status, 0) == child);
    if (WIFEXITED(status) && WEXITSTATUS(status) == EXIT_SUCCESS) return true;
    shrink_name(failure, status);
    return false;
}

bool sim_run_try(const sim_run *run, sim_failure *failure) {
    return sim_run_arrive(run, BK_SITUATIONS_COUNT, failure);
}

// Making it shorter -------------------------------------------------------------------------------

static bool shrink_fails(const sim_run *run, const sim_failure *failure) {
    static sim_failure other;
    return !sim_run_try(run, &other) && strcmp(other.what, failure->what) == 0;
}

/// Takes away parts of `size` actions, from the last one to the first. True if some was not needed.
static bool shrink_parts(sim_run *run, const sim_failure *failure, uint32_t size, time_t until) {
    bool has_changed = false;
    static sim_run less;
    for (uint32_t end = run->steps_count; end > 0 && time(NULL) < until;) {
        const uint32_t start = end > size ? end - size : 0;
        less = *run;
        (void)memmove(
            &less.steps[start], &run->steps[end], sizeof(run->steps[0]) * (run->steps_count - end));
        less.steps_count -= end - start;
        if (shrink_fails(&less, failure)) {
            *run = less;
            has_changed = true;
        }
        end = start;
    }
    return has_changed;
}

/// Smaller numbers take the first choices of everything.
static void shrink_numbers(sim_run *run, const sim_failure *failure, time_t until) {
    for (uint32_t index = 0; index <= run->steps_count; index += 1) {
        uint64_t *number = index == run->steps_count ? &run->setup : &run->steps[index].choices;
        for (uint32_t bits = 0; bits < WIDTH_BITS && time(NULL) < until; bits += 4) {
            const uint64_t before = *number;
            const uint64_t smaller = before & ((UINT64_C(1) << bits) - 1U);
            if (smaller == before) break;
            *number = smaller;
            if (shrink_fails(run, failure)) break;
            *number = before;
        }
    }
}

void sim_run_shrink(sim_run *run, const sim_failure *failure, uint32_t seconds) {
    const time_t until = time(NULL) + (time_t)seconds;
    bool has_changed = true;
    for (uint32_t turn = 0; turn < 3 && has_changed && time(NULL) < until; turn += 1) {
        has_changed = false;
        for (uint32_t size = (run->steps_count + 1U) / 2U; size > 0; size /= 2U) {
            has_changed = shrink_parts(run, failure, size, until) || has_changed;
        }
        shrink_numbers(run, failure, until);
    }
}

/// `run` is what is left of one with so many actions.
static void judge_say(const sim_run *run, uint32_t steps_count) {
    static char text[SIM_RUN_TEXT_BYTES];
    sim_run_write(run, text, sizeof(text));
    (void)fprintf(stderr, "%u actions of %u are enough. As a test, and for `simulator --say`:\n",
        run->steps_count, steps_count);
    (void)fprintf(stderr, "    \"%s\"\n", text);
}

bool sim_run_judge(const sim_run *run, const char *name, uint32_t shrink_seconds) {
    static sim_failure failure;
    if (sim_run_try(run, &failure)) return true;
    (void)fprintf(stderr, "%s fails: %s\n", name, failure.what);
    static sim_run less;
    less = *run;
    if (shrink_seconds > 0) sim_run_shrink(&less, &failure, shrink_seconds);
    judge_say(&less, run->steps_count);
    if (shrink_seconds == 0 || strstr(failure.report, "SUMMARY") != NULL) {
        (void)fprintf(stderr, "%s\n", failure.report);
    }
    return false;
}

bool sim_run_judge_found(const sim_run *run, const char *name, bk_situation situation) {
    static sim_failure failure;
    if (sim_run_arrive(run, situation, &failure)) return true;
    (void)fprintf(stderr, "%s fails: %s\n%s\n", name, failure.what, failure.report);
    judge_say(run, run->steps_count);
    return false;
}

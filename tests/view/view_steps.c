// Plays random steps with a model of the view for as long as it is asked, which is how G3.2 is
// measured: patching the rows equals making them again, over 10 million steps. It is built with the
// tests and nobody runs it with them, because it takes many minutes.
//
// Usage: view_steps MODEL SEED EVERY STEPS
//
// MODEL is `projection`, `cursor_rows` or `frame`. It plays all of SEED, then SEED + EVERY, and so
// on, until there were at least STEPS. So 0 4 N, 1 4 N, 2 4 N and 3 4 N are four parts without a
// seed in common. If something fails it says the seed and the step, and `MODEL THAT_SEED 1 1` gets
// to the same place.
//
// Each step is some change by chance and a comparison. The header of each model says with what. At
// the end it writes how much was compared.
#include "test.h"
#include "view/cursor_rows_model.h"
#include "view/frame_model.h"
#include "view/model_counts.h"
#include "view/projection_model.h"

#include <inttypes.h>
#include <stddef.h>
#include <stdint.h>
#include <stdio.h>
#include <stdlib.h>
#include <string.h>
#include <sys/mman.h>
#include <sys/types.h>
#include <sys/wait.h>
#include <unistd.h>

#define SESSION_BYTES (1U << 16U) // Of each seed.
#define SESSION_SECONDS_MAX 600U  // A step that never ends is a failure too.
#define NEWS_STEPS 500000U

typedef void (*model_run)(const uint8_t *actions, uint32_t action_bytes, model_counts *counts);

typedef struct model_kind {
    const char *name;
    model_run run;
} model_kind;

// Both processes see it, so what the one that plays was doing is known however it ends.
typedef struct progress {
    model_counts counts;
    uint64_t seed;
    uint64_t seeds;
    uint64_t seed_steps; // The steps before the ones of this seed.
} progress;

static struct {
    model_run run;
    uint64_t seed;
    uint64_t every;
    uint64_t steps;
    progress *progress;
} asked;

static void steps_play(void) {
    static uint8_t actions[SESSION_BYTES];
    progress *now = asked.progress;
    now->seed = asked.seed;
    uint64_t news = NEWS_STEPS;
    while (now->counts.steps < asked.steps) {
        if (now->seeds > 0) now->seed += asked.every;
        now->seed_steps = now->counts.steps;
        now->seeds += 1;
        test_random random = {.state = now->seed};
        for (uint32_t at = 0; at < SESSION_BYTES; at += 1) {
            actions[at] = (uint8_t)(test_random_next(&random) >> 8U);
        }
        (void)alarm(SESSION_SECONDS_MAX);
        asked.run(actions, SESSION_BYTES, &now->counts);
        TEST_CHECK(now->counts.steps > now->seed_steps);
        if (now->counts.steps < news) continue;
        (void)printf("%" PRIu64 " steps\n", now->counts.steps);
        (void)fflush(stdout);
        news += NEWS_STEPS;
    }
}

static model_run model_find(const char *name) {
    static const model_kind kinds[] = {
        {.name = "projection", .run = projection_model_run},
        {.name = "cursor_rows", .run = cursor_rows_model_run},
        {.name = "frame", .run = frame_model_run},
    };
    for (uint32_t index = 0; index < sizeof(kinds) / sizeof(kinds[0]); index += 1) {
        if (strcmp(kinds[index].name, name) == 0) return kinds[index].run;
    }
    test_fail("a model", name, 0);
}

static uint64_t number_read(const char *text) {
    char *end = NULL;
    const uint64_t number = strtoull(text, &end, 10);
    TEST_CHECK(end != text);
    TEST_CHECK(*end == 0);
    return number;
}

int main(int argc, char **argv) {
    static const test_case cases[] = {TEST_CASE(steps_play)};
    if (argc != 5) test_fail("view_steps MODEL SEED EVERY STEPS", __FILE__, __LINE__);
    asked.run = model_find(argv[1]);
    asked.seed = number_read(argv[2]);
    asked.every = number_read(argv[3]);
    asked.steps = number_read(argv[4]);
    TEST_CHECK(asked.every > 0);
    TEST_CHECK(asked.steps > 0);
    asked.progress = mmap(
        NULL, sizeof(progress), PROT_READ | PROT_WRITE, MAP_SHARED | MAP_ANONYMOUS, -1, 0);
    TEST_CHECK(asked.progress != MAP_FAILED);

    (void)fflush(NULL);
    const pid_t child = fork();
    TEST_CHECK(child >= 0);
    if (child == 0) return test_run(cases, 1);
    int status = 0;
    TEST_CHECK(waitpid(child, &status, 0) == child);
    const progress *done = asked.progress;
    const model_counts *counts = &done->counts;
    for (uint32_t index = 0; index < counts->names_count; index += 1) {
        (void)printf("%16" PRIu64 "  %s\n", counts->counts[index], counts->names[index]);
    }
    (void)printf("%16" PRIu64 "  steps in %" PRIu64 " seeds, from %" PRIu64 " every %" PRIu64 "\n",
        counts->steps, done->seeds, asked.seed, asked.every);
    (void)printf(
        "%16" PRIu64 "  of them compared with all of it made from nothing\n", counts->rebuilt);
    if (WIFEXITED(status) && WEXITSTATUS(status) == EXIT_SUCCESS) return EXIT_SUCCESS;
    (void)printf("FAILED in %s, seed %" PRIu64 ", step %" PRIu64 " of it (%s %d)\n", argv[1],
        done->seed, counts->steps - done->seed_steps, WIFEXITED(status) ? "exit" : "signal",
        WIFEXITED(status) ? WEXITSTATUS(status) : WTERMSIG(status));
    return EXIT_FAILURE;
}

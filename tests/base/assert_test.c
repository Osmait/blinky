#include "base/assert.h"

#include "test.h"

#include <pthread.h>
#include <signal.h>
#include <stdatomic.h>
#include <stddef.h>
#include <stdint.h>

#define THREADS 2U
#define ROUNDS 2000U

static volatile uint32_t one = 1; // The compiler cannot know that it is always 1.

static void one_equals_two(void) {
    BK_ASSERT(one == 2);
}

static void a_false_fact_stops_the_program(void) {
    TEST_CHECK_ASSERTS(one_equals_two, "one == 2");
}

static void a_true_fact_does_nothing(void) {
    BK_ASSERT(one == 1);
    bk_assert_handler_set(NULL, NULL);
    BK_ASSERT(one != 2);
}

// Threads that fail at once. The one that has the handler leaves in it, and the others stop at the
// trap, which would end the program, and leave in its signal.
typedef struct failing {
    atomic_uint ready;
    atomic_uint handled;
    atomic_uint trapped;
} failing;

static _Thread_local failing *failing_now;

static _Noreturn void on_failure(
    void *context, const char *condition, const char *file, uint32_t line) {
    failing *self = context;
    (void)condition;
    (void)file;
    (void)line;
    (void)atomic_fetch_add(&self->handled, 1U);
    pthread_exit(NULL);
}

static _Noreturn void on_trap(int number) {
    (void)number;
    (void)atomic_fetch_add(&failing_now->trapped, 1U);
    // The thread stopped by itself at the trap, and not in the middle of something of the system.
    // NOLINTNEXTLINE(bugprone-signal-handler,cert-msc54-cpp,cert-sig30-c)
    pthread_exit(NULL);
}

static void *fail_with_others(void *context) {
    failing *self = context;
    failing_now = self;
    (void)atomic_fetch_add(&self->ready, 1U);
    while (atomic_load(&self->ready) < THREADS) {
    }
    BK_ASSERT(one == 2);
    return NULL;
}

// Two threads that find an error at the same time call the handler only once (#333).
static void only_one_thread_has_the_handler(void) {
    for (uint32_t round = 0; round < ROUNDS; round += 1) {
        failing self = {.ready = 0};
        bk_assert_handler_set(on_failure, &self);
        // A trap is one or the other. They may last for one time only, and one is enough.
        TEST_CHECK(signal(SIGILL, on_trap) != SIG_ERR);
        TEST_CHECK(signal(SIGTRAP, on_trap) != SIG_ERR);
        // glibc keeps this type in a header that nobody may include.
        // NOLINTNEXTLINE(misc-include-cleaner)
        pthread_t threads[THREADS];
        for (uint32_t index = 0; index < THREADS; index += 1) {
            TEST_CHECK(pthread_create(&threads[index], NULL, fail_with_others, &self) == 0);
        }
        for (uint32_t index = 0; index < THREADS; index += 1) {
            TEST_CHECK(pthread_join(threads[index], NULL) == 0);
        }
        TEST_CHECK(atomic_load(&self.handled) == 1);
        TEST_CHECK(atomic_load(&self.trapped) == THREADS - 1U);
    }
    (void)signal(SIGILL, SIG_DFL);
    (void)signal(SIGTRAP, SIG_DFL);
}

int main(void) {
    static const test_case cases[] = {
        TEST_CASE(a_false_fact_stops_the_program),
        TEST_CASE(a_true_fact_does_nothing),
        TEST_CASE(only_one_thread_has_the_handler),
    };
    return test_run(cases, sizeof(cases) / sizeof(cases[0]));
}

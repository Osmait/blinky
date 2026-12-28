#include "test.h"

#include "base/assert.h"

#include <stdbool.h>
#include <stddef.h>
#include <stdint.h>
#include <stdio.h>
#include <stdlib.h>
#include <string.h>
#include <sys/resource.h>
#include <sys/types.h>
#include <sys/wait.h>
#include <unistd.h>

#ifdef BLK_SEEN
#include "base/seen.h"

#include <stdatomic.h>
#endif

#define TEST_ASSERT_EXPECTED 42
#define TEST_ASSERT_OTHER 43

_Noreturn void test_fail(const char *condition, const char *file, uint32_t line) {
    (void)fprintf(stderr, "%s:%u: failed: %s\n", file, line, condition);
    exit(EXIT_FAILURE);
}

static _Noreturn void test_assert_unexpected(
    void *context, const char *condition, const char *file, uint32_t line) {
    (void)context;
    test_fail(condition, file, line);
}

static _Noreturn void test_assert_handler(
    void *context, const char *condition, const char *file, uint32_t line) {
    const char *expected = context;
    if (strstr(condition, expected) != NULL) _exit(TEST_ASSERT_EXPECTED);
    (void)fprintf(stderr, "%s:%u: another assertion: %s\n", file, line, condition);
    _exit(TEST_ASSERT_OTHER);
}

void test_check_asserts(void (*run)(void), const char *condition, const char *file, uint32_t line) {
    (void)fflush(NULL);
    const pid_t child = fork();
    if (child < 0) test_fail("fork", file, line);
    if (child == 0) {
        char expected[128];
        (void)snprintf(expected, sizeof(expected), "%s", condition);
        bk_assert_handler_set(test_assert_handler, expected);
        run();
        _exit(EXIT_SUCCESS);
    }
    int status = 0;
    if (waitpid(child, &status, 0) != child) test_fail("waitpid", file, line);
    if (!WIFEXITED(status)) test_fail(condition, file, line);
    if (WEXITSTATUS(status) != TEST_ASSERT_EXPECTED) test_fail(condition, file, line);
}

// Sanitizers reserve terabytes of addresses, so CMake limits those builds with their own options. A
// process of macOS starts with more addresses than the limit, and then the system refuses it.
static void test_limit_memory(void) {
#if !defined(TEST_SANITIZED) && !defined(__APPLE__)
    const rlim_t size_bytes_max = (rlim_t)1 << 30U;
    const struct rlimit limit = {.rlim_cur = size_bytes_max, .rlim_max = size_bytes_max};
    TEST_CHECK(setrlimit(RLIMIT_AS, &limit) == 0);
#endif
}

static test_part test_part_read(const char *name) {
    const char *asked = getenv(name);
    if (asked == NULL) return (test_part){.at = 0, .count = 1};
    char *end = NULL;
    const uint64_t at = strtoull(asked, &end, 10);
    TEST_CHECK(end != asked && end[0] == '/');
    const char *of = end + 1;
    const uint64_t count = strtoull(of, &end, 10);
    TEST_CHECK(end != of && end[0] == 0);
    TEST_CHECK(at < count && count < 100);
    return (test_part){.at = (uint32_t)at, .count = (uint32_t)count};
}

test_part test_part_asked(void) {
    return test_part_read("BLINKY_TEST_PART");
}

/// With BLINKY_TEST_CASES, as `1/4`, a run has only the cases whose number is one more than a
/// multiple of four, so that the parts of a slow program run at the same time.
static bool test_is_asked(uint32_t index) {
    const test_part part = test_part_read("BLINKY_TEST_CASES");
    return index % part.count == part.at;
}

// The situations ---------------------------------------------------------------------------------

#ifdef BLK_SEEN
/// With BLINKY_SEEN, the names of the ones that the program got to go to that file.
void test_seen_save(void) {
    static const char *const names[] = {
#define TEST_NAME(name) #name,
        BK_SITUATIONS(TEST_NAME)
#undef TEST_NAME
    };
    const char *path = getenv("BLINKY_SEEN");
    if (path == NULL) return;
    char text[4096];
    size_t bytes = 0;
    for (uint32_t index = 0; index < BK_SITUATIONS_COUNT; index += 1) {
        if (!atomic_load_explicit(&bk_seen[index], memory_order_relaxed)) continue;
        const int added = snprintf(&text[bytes], sizeof(text) - bytes, "%s\n", names[index]);
        if (added <= 0 || (size_t)added >= sizeof(text) - bytes) abort();
        bytes += (size_t)added;
    }
    // Several processes of a program write in it at the same time, and each one in one go.
    FILE *file = fopen(path, "a");
    if (file == NULL || fwrite(text, 1, bytes, file) != bytes || fclose(file) != 0) abort();
}

void test_seen_start(void) {
    const char *path = getenv("BLINKY_SEEN");
    if (path == NULL) return;
    FILE *file = fopen(path, "w"); // What it did the last time does not count.
    if (file == NULL || fclose(file) != 0 || atexit(test_seen_save) != 0) abort();
}
#else
void test_seen_save(void) {
}

void test_seen_start(void) {
}
#endif

int test_run(const test_case *cases, uint32_t case_count) {
    test_limit_memory();
    TEST_CHECK(case_count > 0);
    test_seen_start();
    bk_assert_handler_set(test_assert_unexpected, NULL);
    for (uint32_t index = 0; index < case_count; index += 1) {
        if (!test_is_asked(index)) continue;
        (void)printf("%s\n", cases[index].name);
        cases[index].run();
    }
    return EXIT_SUCCESS;
}

void test_text_add(char *text, size_t text_max, const char *more) {
    const size_t size = strlen(text);
    const size_t more_size = strlen(more);
    TEST_CHECK(size + more_size < text_max);
    (void)memcpy(&text[size], more, more_size + 1U);
}

uint32_t test_random_next(test_random *random) {
    // SplitMix64. Any seed works, also zero.
    random->state += 0x9E3779B97F4A7C15U;
    uint64_t mixed = random->state;
    mixed = (mixed ^ (mixed >> 30U)) * 0xBF58476D1CE4E5B9U;
    mixed = (mixed ^ (mixed >> 27U)) * 0x94D049BB133111EBU;
    return (uint32_t)((mixed ^ (mixed >> 31U)) >> 32U);
}

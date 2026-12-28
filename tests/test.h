// The smallest test library that does the job. Each test file is one program.
#pragma once

#include <stddef.h>
#include <stdint.h>

typedef struct test_case {
    const char *name;
    void (*run)(void);
} test_case;

#define TEST_CASE(function) {.name = #function, .run = (function)}
#define TEST_CHECK(condition)                                                                      \
    ((condition) ? (void)0 : test_fail(#condition, __FILE__, (uint32_t)__LINE__))

/// Checks that `run` breaks an assertion whose text contains `condition`. It runs in another
/// process.
#define TEST_CHECK_ASSERTS(run, condition)                                                         \
    test_check_asserts((run), (condition), __FILE__, (uint32_t)__LINE__)

_Noreturn void test_fail(const char *condition, const char *file, uint32_t line);
void test_check_asserts(void (*run)(void), const char *condition, const char *file, uint32_t line);

/// With BLINKY_SEEN, which situations of `src/base/seen.h` the program gets to go to that file when
/// it ends. `test_run` does it, and a `main` without it has to.
void test_seen_start(void);

/// Writes them now. Only a process that ends without `exit` has to call it.
void test_seen_save(void);

/// A slow test that repeats something many times does it in parts, which run at the same time. With
/// BLINKY_TEST_PART, as `1/12`, this is the second one of twelve, and without it the only one.
typedef struct test_part {
    uint32_t at;
    uint32_t count;
} test_part;

test_part test_part_asked(void);

/// Runs every case and returns what `main` must return. The process gets a limit of memory first.
int test_run(const test_case *cases, uint32_t case_count);

/// Puts `more` after `text`, which has room for `text_max` bytes with its last zero.
void test_text_add(char *text, size_t text_max, const char *more);

/// Numbers that look random and are the same in every run with the same seed.
typedef struct test_random {
    uint64_t state;
} test_random;

uint32_t test_random_next(test_random *random);

// Some seconds of bytes at random in each fuzzer, before libFuzzer starts. It makes its inputs from
// others that gave something new, and stays near them for minutes. An input of the full length,
// each byte one of an action, goes through hundreds of them in any order: in seconds it found what
// libFuzzer had not in a night.
//
// With BLINKY_FUZZ_RANDOM, as `2/512`: so many seconds, and so many bytes. An input that fails is
// written as libFuzzer does, and repeated in the same way.
#include "fuzz_random.h"

#include <fcntl.h>
#include <sanitizer/common_interface_defs.h>
#include <signal.h>
#include <stdbool.h>
#include <stddef.h>
#include <stdint.h>
#include <stdio.h>
#include <stdlib.h>
#include <string.h>
#include <time.h>
#include <unistd.h>

#define BYTES_MAX 4096U
#define INPUT_SECONDS 60U // As `-timeout` of libFuzzer.

// libFuzzer and the sanitizers choose these names.
// NOLINTNEXTLINE(misc-use-internal-linkage,readability-identifier-naming,readability-non-const*)
int LLVMFuzzerInitialize(int *count, char ***arguments);
// NOLINTNEXTLINE(readability-identifier-naming,readability-redundant-declaration)
int LLVMFuzzerTestOneInput(const uint8_t *data, size_t size_bytes);

__attribute__((weak)) void fuzz_start(int count, char *const *arguments) {
    (void)count;
    (void)arguments;
}

static uint8_t input[BYTES_MAX];
static size_t input_bytes; // Zero when none is running.
static char input_name[64];

static void say(const char *text) {
    if (write(STDERR_FILENO, text, strlen(text)) < 0) _exit(EXIT_FAILURE);
}

// Only with what a signal may call.
static void input_keep(void) {
    if (input_bytes == 0) return;
    const int file = open(input_name, O_WRONLY | O_CREAT | O_TRUNC, 0600);
    if (file < 0) return;
    const bool is_kept = write(file, input, input_bytes) == (ssize_t)input_bytes;
    (void)close(file);
    input_bytes = 0;
    say(is_kept ? "bytes at random: the input is in " : "bytes at random: no room for ");
    say(input_name);
    say("\n");
}

static _Noreturn void input_is_late(int number) {
    (void)number;
    say("bytes at random: an input takes more than a minute\n");
    input_keep();
    _exit(EXIT_FAILURE);
}

static uint64_t random_next(uint64_t *state) {
    *state += 0x9E3779B97F4A7C15U;
    uint64_t mixed = *state;
    mixed = (mixed ^ (mixed >> 30U)) * 0xBF58476D1CE4E5B9U;
    mixed = (mixed ^ (mixed >> 27U)) * 0x94D049BB133111EBU;
    return mixed ^ (mixed >> 31U);
}

static void random_run(uint64_t seed, size_t bytes_max) {
    uint64_t state = seed;
    // Half of them of the full length.
    const uint64_t size = random_next(&state);
    const size_t bytes = size % 2U == 0 ? bytes_max : 1U + (size_t)((size / 2U) % bytes_max);
    // And half of them with many small numbers, which is what the first action of a list has.
    const uint64_t mask = random_next(&state) % 2U == 0 ? 0xFFU : 0x0FU;
    for (size_t at = 0; at < bytes; at += 1) {
        const uint64_t one = random_next(&state);
        input[at] = (uint8_t)((one >> 8U) & (one % 4U == 0 ? 0xFFU : mask));
    }
    (void)snprintf(
        input_name, sizeof(input_name), "crash-random-%016llx", (unsigned long long)seed);
    input_bytes = bytes;
    (void)alarm(INPUT_SECONDS);
    // libFuzzer gives a copy too, so that a read after the end is seen.
    uint8_t *copy = malloc(bytes);
    if (copy == NULL) abort();
    memcpy(copy, input, bytes);
    (void)LLVMFuzzerTestOneInput(copy, bytes);
    free(copy);
    input_bytes = 0;
}

// NOLINTNEXTLINE(readability-identifier-naming,readability-non-const-parameter): as it is above.
int LLVMFuzzerInitialize(int *count, char ***arguments) {
    fuzz_start(*count, *arguments);
    const char *asked = getenv("BLINKY_FUZZ_RANDOM");
    // With an input to repeat there is nothing else to do.
    const bool is_repeating = *count == 2 && (*arguments)[1][0] != '-' &&
                              access((*arguments)[1], R_OK) == 0;
    if (asked == NULL || is_repeating) return 0;
    char *end = NULL;
    const unsigned long seconds = strtoul(asked, &end, 10);
    const size_t bytes = *end == '/' ? strtoul(&end[1], NULL, 10) : 0;
    if (bytes == 0 || bytes > BYTES_MAX) {
        (void)fprintf(stderr, "BLINKY_FUZZ_RANDOM is as `2/512`, with up to %u bytes\n", BYTES_MAX);
        exit(EXIT_FAILURE);
    }
    (void)atexit(input_keep);
    __sanitizer_set_death_callback(input_keep);
    (void)signal(SIGALRM, input_is_late);
    const time_t start = time(NULL);
    uint64_t seed = ((uint64_t)start << 20U) ^ (uint64_t)getpid();
    uint64_t runs = 0;
    while (time(NULL) - start < (time_t)seconds) {
        random_run(random_next(&seed), bytes);
        runs += 1;
    }
    (void)alarm(0);
    (void)signal(SIGALRM, SIG_DFL);
    (void)fprintf(
        stderr, "bytes at random: %llu inputs in %lu s\n", (unsigned long long)runs, seconds);
    return 0;
}

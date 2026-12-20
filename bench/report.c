#include "report.h"

#include "test.h"

#include <stdint.h>
#include <stdio.h>
#include <stdlib.h>
#include <time.h>

static uint32_t samples[REPORT_SAMPLES_MAX];
static uint32_t samples_count;

uint64_t report_now(void) {
    struct timespec now;
    // Its header is a private one of the system. NOLINTNEXTLINE(misc-include-cleaner)
    TEST_CHECK(clock_gettime(CLOCK_MONOTONIC, &now) == 0);
    return ((uint64_t)now.tv_sec * 1000000000U) + (uint64_t)now.tv_nsec;
}

void report_add(uint64_t nanoseconds) {
    TEST_CHECK(samples_count < REPORT_SAMPLES_MAX);
    samples[samples_count] = nanoseconds < UINT32_MAX ? (uint32_t)nanoseconds : UINT32_MAX;
    samples_count += 1;
}

static int sample_compare(const void *left, const void *right) {
    const uint32_t first = *(const uint32_t *)left;
    const uint32_t second = *(const uint32_t *)right;
    return (first > second) - (first < second);
}

static uint32_t sample_at(uint32_t percent) {
    return samples[(uint64_t)samples_count * percent / 100U];
}

void report_times(const report_about *about, const char *name) {
    TEST_CHECK(samples_count > 0);
    qsort(samples, samples_count, sizeof(samples[0]), sample_compare);
    (void)printf("time\t%s\t%u\t%s\t%s\t%u\t%u\t%u\t%u\n", about->kind, about->size_mib,
        about->state, name, sample_at(50), sample_at(95), sample_at(99),
        samples[samples_count - 1U]);
    (void)fflush(stdout);
    samples_count = 0;
}

void report_value(const report_about *about, const char *name, double value) {
    (void)printf(
        "value\t%s\t%u\t%s\t%s\t%.4f\n", about->kind, about->size_mib, about->state, name, value);
    (void)fflush(stdout);
}

// Times of many calls, and the line that is written with them.
#pragma once

#include <stdint.h>

#define REPORT_SAMPLES_MAX 200000U

/// What every line starts with.
typedef struct report_about {
    const char *kind;
    uint32_t size_mib;
    const char *state; // `new` or `edited`.
} report_about;

/// Nanoseconds of a clock that only goes forward.
uint64_t report_now(void);

void report_add(uint64_t nanoseconds);

/// Writes `time  KIND  MIB  STATE  NAME  p50  p95  p99  max`, in nanoseconds, and starts again.
void report_times(const report_about *about, const char *name);

/// Writes `value  KIND  MIB  STATE  NAME  VALUE`.
void report_value(const report_about *about, const char *name, double value);

/// Bytes of this process that are in memory. The pages that nobody touched are not.
uint64_t report_resident_bytes(void);

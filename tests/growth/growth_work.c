// The compiler calls the first function in each piece of code without a jump of the library that is
// counted. The linker sends the others here, as what they do has no jumps to count.
#include "growth.h"

#include <stddef.h>
#include <stdint.h>

#define BYTES_OF_A_STEP 16U

static uint64_t work;

uint64_t growth_work(void) {
    return work;
}

void growth_work_start(void) {
    work = 0;
}

// The names are of the compiler and of the linker, which are the ones that call them.
// NOLINTBEGIN(bugprone-reserved-*,cert-dcl*,readability-identifier-naming)
// NOLINTBEGIN(misc-use-internal-linkage)
void __sanitizer_cov_trace_pc(void);
void *__real_memcpy(void *to, const void *from, size_t size_bytes);
void *__real_memmove(void *to, const void *from, size_t size_bytes);
void *__real_memset(void *to, int value, size_t size_bytes);
int __real_memcmp(const void *left, const void *right, size_t size_bytes);
void *__wrap_memcpy(void *to, const void *from, size_t size_bytes);
void *__wrap_memmove(void *to, const void *from, size_t size_bytes);
void *__wrap_memset(void *to, int value, size_t size_bytes);
int __wrap_memcmp(const void *left, const void *right, size_t size_bytes);

void __sanitizer_cov_trace_pc(void) {
    work += 1;
}

void *__wrap_memcpy(void *to, const void *from, size_t size_bytes) {
    work += size_bytes / BYTES_OF_A_STEP;
    return __real_memcpy(to, from, size_bytes);
}

void *__wrap_memmove(void *to, const void *from, size_t size_bytes) {
    work += size_bytes / BYTES_OF_A_STEP;
    return __real_memmove(to, from, size_bytes);
}

void *__wrap_memset(void *to, int value, size_t size_bytes) {
    work += size_bytes / BYTES_OF_A_STEP;
    return __real_memset(to, value, size_bytes);
}

int __wrap_memcmp(const void *left, const void *right, size_t size_bytes) {
    work += size_bytes / BYTES_OF_A_STEP;
    return __real_memcmp(left, right, size_bytes);
}
// NOLINTEND(misc-use-internal-linkage)
// NOLINTEND(bugprone-reserved-*,cert-dcl*,readability-identifier-naming)

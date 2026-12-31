// The compiler calls the first function in each piece of code without a jump of the library that is
// counted. The linker sends the others here, as what they do has no jumps to count.
#include "growth.h"

#include <stddef.h>
#include <stdint.h>

#ifdef __APPLE__
#include <dlfcn.h>
#include <stdlib.h>
#endif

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
#ifdef __clang__
#pragma clang diagnostic push
#pragma clang diagnostic ignored "-Wreserved-identifier" // They are, and nobody here chose them.
#endif
void __sanitizer_cov_trace_pc(void);

void __sanitizer_cov_trace_pc(void) {
    work += 1;
}

#ifndef GROWTH_ONLY_JUMPS
#define BYTES_OF_A_STEP 16U

#ifdef __APPLE__
// The linker of macOS has no `--wrap`. There the calls of a program go to its own functions before
// the ones of the system, so it has these ones, and asks for the others by their name. The compiler
// also changes there a `memset` of zeros into a `bzero`.
#define WORK_OWN(name) own_##name
#define WORK_REAL(name) work_##name
#define WORK_NAMED(name) __asm__("_" #name) // How the linker knows it.

typedef void *work_move(void *to, const void *from, size_t size_bytes);
typedef void *work_set(void *to, int value, size_t size_bytes);
typedef void work_clear(void *to, size_t size_bytes);
typedef int work_compare(const void *left, const void *right, size_t size_bytes);

/// The function of the system that comes after the one of the program.
static void *work_next(const char *name) {
    void *found = dlsym(RTLD_NEXT, name);
    if (found == NULL) abort();
    return found;
}

static void *work_memcpy(void *to, const void *from, size_t size_bytes) {
    static work_move *real;
    if (real == NULL) real = (work_move *)work_next("memcpy");
    return real(to, from, size_bytes);
}

static void *work_memmove(void *to, const void *from, size_t size_bytes) {
    static work_move *real;
    if (real == NULL) real = (work_move *)work_next("memmove");
    return real(to, from, size_bytes);
}

static void *work_memset(void *to, int value, size_t size_bytes) {
    static work_set *real;
    if (real == NULL) real = (work_set *)work_next("memset");
    return real(to, value, size_bytes);
}

static int work_memcmp(const void *left, const void *right, size_t size_bytes) {
    static work_compare *real;
    if (real == NULL) real = (work_compare *)work_next("memcmp");
    return real(left, right, size_bytes);
}

void own_bzero(void *to, size_t size_bytes) WORK_NAMED(bzero);

void own_bzero(void *to, size_t size_bytes) {
    static work_clear *real;
    if (real == NULL) real = (work_clear *)work_next("bzero");
    work += size_bytes / BYTES_OF_A_STEP;
    real(to, size_bytes);
}
#else
#define WORK_OWN(name) __wrap_##name
#define WORK_REAL(name) __real_##name
#define WORK_NAMED(name)

void *WORK_REAL(memcpy)(void *to, const void *from, size_t size_bytes);
void *WORK_REAL(memmove)(void *to, const void *from, size_t size_bytes);
void *WORK_REAL(memset)(void *to, int value, size_t size_bytes);
int WORK_REAL(memcmp)(const void *left, const void *right, size_t size_bytes);
#endif
void *WORK_OWN(memcpy)(void *to, const void *from, size_t size_bytes) WORK_NAMED(memcpy);
void *WORK_OWN(memmove)(void *to, const void *from, size_t size_bytes) WORK_NAMED(memmove);
void *WORK_OWN(memset)(void *to, int value, size_t size_bytes) WORK_NAMED(memset);
int WORK_OWN(memcmp)(const void *left, const void *right, size_t size_bytes) WORK_NAMED(memcmp);

void *WORK_OWN(memcpy)(void *to, const void *from, size_t size_bytes) {
    work += size_bytes / BYTES_OF_A_STEP;
    return WORK_REAL(memcpy)(to, from, size_bytes);
}

void *WORK_OWN(memmove)(void *to, const void *from, size_t size_bytes) {
    work += size_bytes / BYTES_OF_A_STEP;
    return WORK_REAL(memmove)(to, from, size_bytes);
}

void *WORK_OWN(memset)(void *to, int value, size_t size_bytes) {
    work += size_bytes / BYTES_OF_A_STEP;
    return WORK_REAL(memset)(to, value, size_bytes);
}

int WORK_OWN(memcmp)(const void *left, const void *right, size_t size_bytes) {
    work += size_bytes / BYTES_OF_A_STEP;
    return WORK_REAL(memcmp)(left, right, size_bytes);
}
#endif
#ifdef __clang__
#pragma clang diagnostic pop
#endif
// NOLINTEND(misc-use-internal-linkage)
// NOLINTEND(bugprone-reserved-*,cert-dcl*,readability-identifier-naming)

// Memory without libc, and what AddressSanitizer needs to understand memory that never goes back to
// `malloc`.
#pragma once

#include "base/assert.h"

#include <stdbool.h>
#include <stddef.h>
#include <stdint.h>

#if defined(__SANITIZE_ADDRESS__)
#define ED_ASAN 1
#elif defined(__has_feature)
#if __has_feature(address_sanitizer)
#define ED_ASAN 1
#endif
#endif

#ifdef ED_ASAN
#include <sanitizer/asan_interface.h>
// Bytes nobody may touch between two pieces of an arena, so that writing past the end is caught.
#define ED_MEMORY_GAP_BYTES 16U
#else
#define ED_MEMORY_GAP_BYTES 0U
#endif

#if defined(__has_feature)
#if __has_feature(memory_sanitizer)
#include <sanitizer/msan_interface.h>
#define ED_MSAN 1
#endif
#endif

/// From here on, touching these bytes is an error that AddressSanitizer reports.
static inline void ed_memory_forbid(const void *memory, uint64_t size_bytes) {
    ED_ASSERT(memory != NULL);
    ED_ASSERT(size_bytes <= SIZE_MAX);
#ifdef ED_ASAN
    __asan_poison_memory_region(memory, (size_t)size_bytes);
#endif
}

/// These bytes can be used again.
static inline void ed_memory_allow(const void *memory, uint64_t size_bytes) {
    ED_ASSERT(memory != NULL);
    ED_ASSERT(size_bytes <= SIZE_MAX);
#ifdef ED_ASAN
    __asan_unpoison_memory_region(memory, (size_t)size_bytes);
#endif
}

/// Nobody has written these bytes yet. Reading them before that is an error that MemorySanitizer
/// reports.
static inline void ed_memory_undefined(const void *memory, uint64_t size_bytes) {
    ED_ASSERT(memory != NULL);
    ED_ASSERT(size_bytes <= SIZE_MAX);
#ifdef ED_MSAN
    __msan_allocated_memory(memory, (size_t)size_bytes);
#endif
}

static inline void ed_memory_zero(void *memory, uint64_t size_bytes) {
    ED_ASSERT(memory != NULL);
    ED_ASSERT(size_bytes <= SIZE_MAX);
    __builtin_memset(memory, 0, (size_t)size_bytes);
}

/// The two ranges do not overlap. No bytes is fine, and then the pointers are not looked at.
static inline void ed_memory_copy(void *to, const void *from, uint64_t size_bytes) {
    ED_ASSERT(size_bytes <= SIZE_MAX);
    if (size_bytes == 0) return;
    ED_ASSERT(to != NULL);
    ED_ASSERT(from != NULL);
    __builtin_memcpy(to, from, (size_t)size_bytes);
}

/// The same, but the ranges may overlap.
static inline void ed_memory_move(void *to, const void *from, uint64_t size_bytes) {
    ED_ASSERT(size_bytes <= SIZE_MAX);
    if (size_bytes == 0) return;
    ED_ASSERT(to != NULL);
    ED_ASSERT(from != NULL);
    __builtin_memmove(to, from, (size_t)size_bytes);
}

static inline bool ed_memory_is_equal(const void *left, const void *right, uint64_t size_bytes) {
    ED_ASSERT(size_bytes <= SIZE_MAX);
    if (size_bytes == 0) return true;
    ED_ASSERT(left != NULL);
    ED_ASSERT(right != NULL);
    return __builtin_memcmp(left, right, (size_t)size_bytes) == 0;
}

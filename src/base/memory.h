// Memory without libc, and what AddressSanitizer needs to understand memory that never goes back to
// `malloc`.
#pragma once

#include "base/assert.h"

#include <stdbool.h>
#include <stddef.h>
#include <stdint.h>

#if defined(__SANITIZE_ADDRESS__)
#define BK_ASAN 1
#elif defined(__has_feature)
#if __has_feature(address_sanitizer)
#define BK_ASAN 1
#endif
#endif

#ifdef BK_ASAN
#include <sanitizer/asan_interface.h>
// Bytes nobody may touch between two pieces of an arena, so that writing past the end is caught.
#define BK_MEMORY_GAP_BYTES 16U
#else
#define BK_MEMORY_GAP_BYTES 0U
#endif

#if defined(__has_feature)
#if __has_feature(memory_sanitizer)
#include <sanitizer/msan_interface.h>
#define BK_MSAN 1
#endif
#endif

/// From here on, touching these bytes is an error that AddressSanitizer reports.
static inline void bk_memory_forbid(const void *memory, uint64_t size_bytes) {
    BK_ASSERT(memory != NULL);
    BK_ASSERT(size_bytes <= SIZE_MAX);
#ifdef BK_ASAN
    __asan_poison_memory_region(memory, (size_t)size_bytes);
#endif
}

/// These bytes can be used again.
static inline void bk_memory_allow(const void *memory, uint64_t size_bytes) {
    BK_ASSERT(memory != NULL);
    BK_ASSERT(size_bytes <= SIZE_MAX);
#ifdef BK_ASAN
    __asan_unpoison_memory_region(memory, (size_t)size_bytes);
#endif
}

/// Nobody has written these bytes yet. Reading them before that is an error that MemorySanitizer
/// reports.
static inline void bk_memory_undefined(const void *memory, uint64_t size_bytes) {
    BK_ASSERT(memory != NULL);
    BK_ASSERT(size_bytes <= SIZE_MAX);
#ifdef BK_MSAN
    __msan_allocated_memory(memory, (size_t)size_bytes);
#endif
}

static inline void bk_memory_zero(void *memory, uint64_t size_bytes) {
    BK_ASSERT(memory != NULL);
    BK_ASSERT(size_bytes <= SIZE_MAX);
    __builtin_memset(memory, 0, (size_t)size_bytes);
}

/// The two ranges do not overlap. No bytes is fine, and then the pointers are not looked at.
static inline void bk_memory_copy(void *to, const void *from, uint64_t size_bytes) {
    BK_ASSERT(size_bytes <= SIZE_MAX);
    if (size_bytes == 0) return;
    BK_ASSERT(to != NULL);
    BK_ASSERT(from != NULL);
    __builtin_memcpy(to, from, (size_t)size_bytes);
}

/// The same, but the ranges may overlap.
static inline void bk_memory_move(void *to, const void *from, uint64_t size_bytes) {
    BK_ASSERT(size_bytes <= SIZE_MAX);
    if (size_bytes == 0) return;
    BK_ASSERT(to != NULL);
    BK_ASSERT(from != NULL);
    __builtin_memmove(to, from, (size_t)size_bytes);
}

/// Whether a text that comes from outside starts in some memory of the core, which moves what it
/// has before it copies the text. No bytes are in none.
static inline bool bk_memory_has(
    const void *memory, uint64_t size_bytes, const void *text, uint64_t text_bytes) {
    BK_ASSERT(memory != NULL || size_bytes == 0);
    BK_ASSERT(text != NULL || text_bytes == 0);
    const uintptr_t first = (uintptr_t)memory;
    const uintptr_t start = (uintptr_t)text;
    return text_bytes > 0 && start >= first && start - first < size_bytes;
}

static inline bool bk_memory_is_equal(const void *left, const void *right, uint64_t size_bytes) {
    BK_ASSERT(size_bytes <= SIZE_MAX);
    if (size_bytes == 0) return true;
    BK_ASSERT(left != NULL);
    BK_ASSERT(right != NULL);
    return __builtin_memcmp(left, right, (size_t)size_bytes) == 0;
}

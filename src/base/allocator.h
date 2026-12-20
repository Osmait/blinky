// The memory of the app. It is asked for when an object is created or when the app reserves more,
// and never in the middle of an edit.
#pragma once

#include <stdint.h>

typedef struct blk_allocator {
    void *context;
    /// NULL if there is none. Only the thread that writes calls it.
    void *(*allocate)(void *context, uint64_t size_bytes, uint64_t alignment_bytes);
    /// With the same size and alignment as when it was asked for.
    void (*release)(void *context, void *memory, uint64_t size_bytes, uint64_t alignment_bytes);
} blk_allocator;

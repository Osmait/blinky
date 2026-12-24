#include "base/app_memory.h"

#include "base/arena.h"
#include "base/assert.h"
#include "base/memory.h"
#include "base/result.h"
#include "blinky.h"

#include <stdalign.h>
#include <stdbool.h>
#include <stddef.h>
#include <stdint.h>

bool bk_app_allocator_is_good(const blk_allocator *allocator) {
    BK_ASSERT(allocator != NULL);
    BK_ASSERT((uintptr_t)allocator % alignof(blk_allocator) == 0);
    return allocator->allocate != NULL && allocator->release != NULL;
}

bk_result bk_app_memory_take(const blk_allocator *allocator, bk_arena *arena) {
    BK_ASSERT(bk_arena_is_measuring(arena));
    BK_ASSERT(arena->used_bytes > 0);
    if (!bk_app_allocator_is_good(allocator)) return BK_INVALID;
    const uint64_t size_bytes = arena->used_bytes;
    if (size_bytes > SIZE_MAX) return BK_OUT_OF_MEMORY;
    void *memory = allocator->allocate(
        allocator->context, size_bytes, BK_ARENA_ALIGNMENT_BYTES_MAX);
    if (memory == NULL) return BK_OUT_OF_MEMORY;
    *arena = bk_arena_open(memory, size_bytes);
    return BK_OK;
}

void bk_app_memory_release(const blk_allocator *allocator, void *memory, uint64_t size_bytes) {
    BK_ASSERT(memory != NULL);
    BK_ASSERT(size_bytes > 0);
    const blk_allocator kept = *allocator;
    BK_ASSERT(kept.release != NULL);
    // Its owner may be closed in part, and nothing is told apart from here on.
    bk_memory_allow(memory, size_bytes);
    kept.release(kept.context, memory, size_bytes, BK_ARENA_ALIGNMENT_BYTES_MAX);
}

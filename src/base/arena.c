#include "base/arena.h"

#include "base/assert.h"
#include "base/memory.h"

#include <stdbool.h>
#include <stddef.h>
#include <stdint.h>

static uint64_t arena_align_up(uint64_t offset_bytes, uint32_t alignment_bytes) {
    BK_ASSERT(alignment_bytes > 0);
    BK_ASSERT((alignment_bytes & (alignment_bytes - 1U)) == 0);
    const uint64_t mask = (uint64_t)alignment_bytes - 1U;
    BK_ASSERT(offset_bytes <= UINT64_MAX - mask);
    return (offset_bytes + mask) & ~mask;
}

bk_arena bk_arena_measure(void) {
    return (bk_arena){.memory = NULL, .size_bytes = UINT64_MAX, .used_bytes = 0, .sealed = false};
}

bk_arena bk_arena_open(void *memory, uint64_t size_bytes) {
    BK_ASSERT(memory != NULL);
    BK_ASSERT(size_bytes > 0);
    BK_ASSERT(size_bytes <= SIZE_MAX);
    BK_ASSERT((uintptr_t)memory % BK_ARENA_ALIGNMENT_BYTES_MAX == 0);
    bk_memory_forbid(memory, size_bytes);
    return (bk_arena){.memory = memory, .size_bytes = size_bytes, .used_bytes = 0, .sealed = false};
}

void *bk_arena_take(bk_arena *arena, uint64_t size_bytes, uint32_t alignment_bytes) {
    BK_ASSERT(arena != NULL);
    BK_ASSERT(!arena->sealed);
    BK_ASSERT(size_bytes > 0);
    BK_ASSERT(size_bytes <= UINT64_MAX / 2);
    BK_ASSERT(alignment_bytes <= BK_ARENA_ALIGNMENT_BYTES_MAX);

    const uint64_t start_bytes = arena_align_up(arena->used_bytes, alignment_bytes);
    BK_ASSERT(start_bytes <= arena->size_bytes);
    const uint64_t taken_bytes = size_bytes + BK_MEMORY_GAP_BYTES;
    BK_ASSERT(taken_bytes <= arena->size_bytes - start_bytes);
    arena->used_bytes = start_bytes + taken_bytes;

    if (arena->memory == NULL) return NULL;
    uint8_t *piece = arena->memory + (size_t)start_bytes;
    bk_memory_allow(piece, size_bytes);
    bk_memory_undefined(piece, size_bytes);
    return piece;
}

void bk_arena_seal(bk_arena *arena) {
    BK_ASSERT(arena != NULL);
    BK_ASSERT(!arena->sealed);
    arena->sealed = true;
}

void bk_arena_close(bk_arena *arena) {
    BK_ASSERT(arena != NULL);
    BK_ASSERT(arena->memory != NULL);
    // The block goes back to its owner as it came, so that its allocator can write in it.
    bk_memory_allow(arena->memory, arena->size_bytes);
    *arena = (bk_arena){.memory = NULL, .size_bytes = 0, .used_bytes = 0, .sealed = true};
}

bool bk_arena_is_measuring(const bk_arena *arena) {
    BK_ASSERT(arena != NULL);
    BK_ASSERT(arena->used_bytes <= arena->size_bytes);
    return arena->memory == NULL && !arena->sealed;
}

#include "base/arena.h"

#include "base/assert.h"
#include "base/memory.h"

#include <stdbool.h>
#include <stddef.h>
#include <stdint.h>

static uint64_t arena_align_up(uint64_t offset_bytes, uint32_t alignment_bytes) {
    BLK_ASSERT(alignment_bytes > 0);
    BLK_ASSERT((alignment_bytes & (alignment_bytes - 1U)) == 0);
    const uint64_t mask = (uint64_t)alignment_bytes - 1U;
    BLK_ASSERT(offset_bytes <= UINT64_MAX - mask);
    return (offset_bytes + mask) & ~mask;
}

blk_arena blk_arena_measure(void) {
    return (blk_arena){.memory = NULL, .size_bytes = UINT64_MAX, .used_bytes = 0, .sealed = false};
}

blk_arena blk_arena_open(void *memory, uint64_t size_bytes) {
    BLK_ASSERT(memory != NULL);
    BLK_ASSERT(size_bytes > 0);
    BLK_ASSERT(size_bytes <= SIZE_MAX);
    BLK_ASSERT((uintptr_t)memory % BLK_ARENA_ALIGNMENT_BYTES_MAX == 0);
    blk_memory_forbid(memory, size_bytes);
    return (blk_arena){
        .memory = memory, .size_bytes = size_bytes, .used_bytes = 0, .sealed = false};
}

void *blk_arena_take(blk_arena *arena, uint64_t size_bytes, uint32_t alignment_bytes) {
    BLK_ASSERT(arena != NULL);
    BLK_ASSERT(!arena->sealed);
    BLK_ASSERT(size_bytes > 0);
    BLK_ASSERT(size_bytes <= UINT64_MAX / 2);
    BLK_ASSERT(alignment_bytes <= BLK_ARENA_ALIGNMENT_BYTES_MAX);

    const uint64_t start_bytes = arena_align_up(arena->used_bytes, alignment_bytes);
    BLK_ASSERT(start_bytes <= arena->size_bytes);
    const uint64_t taken_bytes = size_bytes + BLK_MEMORY_GAP_BYTES;
    BLK_ASSERT(taken_bytes <= arena->size_bytes - start_bytes);
    arena->used_bytes = start_bytes + taken_bytes;

    if (arena->memory == NULL) return NULL;
    uint8_t *piece = arena->memory + (size_t)start_bytes;
    blk_memory_allow(piece, size_bytes);
    blk_memory_undefined(piece, size_bytes);
    return piece;
}

void blk_arena_seal(blk_arena *arena) {
    BLK_ASSERT(arena != NULL);
    BLK_ASSERT(!arena->sealed);
    arena->sealed = true;
}

void blk_arena_close(blk_arena *arena) {
    BLK_ASSERT(arena != NULL);
    BLK_ASSERT(arena->memory != NULL);
    // The block goes back to its owner as it came, so that its allocator can write in it.
    blk_memory_allow(arena->memory, arena->size_bytes);
    *arena = (blk_arena){.memory = NULL, .size_bytes = 0, .used_bytes = 0, .sealed = true};
}

bool blk_arena_is_measuring(const blk_arena *arena) {
    BLK_ASSERT(arena != NULL);
    BLK_ASSERT(arena->used_bytes <= arena->size_bytes);
    return arena->memory == NULL && !arena->sealed;
}

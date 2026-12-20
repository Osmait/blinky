#include "base/arena.h"

#include "base/assert.h"
#include "base/memory.h"

#include <stdbool.h>
#include <stddef.h>
#include <stdint.h>

static uint64_t arena_align_up(uint64_t offset_bytes, uint32_t alignment_bytes) {
    ED_ASSERT(alignment_bytes > 0);
    ED_ASSERT((alignment_bytes & (alignment_bytes - 1U)) == 0);
    const uint64_t mask = (uint64_t)alignment_bytes - 1U;
    ED_ASSERT(offset_bytes <= UINT64_MAX - mask);
    return (offset_bytes + mask) & ~mask;
}

ed_arena ed_arena_measure(void) {
    return (ed_arena){.memory = NULL, .size_bytes = UINT64_MAX, .used_bytes = 0, .sealed = false};
}

ed_arena ed_arena_open(void *memory, uint64_t size_bytes) {
    ED_ASSERT(memory != NULL);
    ED_ASSERT(size_bytes > 0);
    ED_ASSERT(size_bytes <= SIZE_MAX);
    ED_ASSERT((uintptr_t)memory % ED_ARENA_ALIGNMENT_BYTES_MAX == 0);
    ed_memory_forbid(memory, size_bytes);
    return (ed_arena){.memory = memory, .size_bytes = size_bytes, .used_bytes = 0, .sealed = false};
}

void *ed_arena_take(ed_arena *arena, uint64_t size_bytes, uint32_t alignment_bytes) {
    ED_ASSERT(arena != NULL);
    ED_ASSERT(!arena->sealed);
    ED_ASSERT(size_bytes > 0);
    ED_ASSERT(size_bytes <= UINT64_MAX / 2);
    ED_ASSERT(alignment_bytes <= ED_ARENA_ALIGNMENT_BYTES_MAX);

    const uint64_t start_bytes = arena_align_up(arena->used_bytes, alignment_bytes);
    ED_ASSERT(start_bytes <= arena->size_bytes);
    const uint64_t taken_bytes = size_bytes + ED_MEMORY_GAP_BYTES;
    ED_ASSERT(taken_bytes <= arena->size_bytes - start_bytes);
    arena->used_bytes = start_bytes + taken_bytes;

    if (arena->memory == NULL) return NULL;
    uint8_t *piece = arena->memory + (size_t)start_bytes;
    ed_memory_allow(piece, size_bytes);
    ed_memory_undefined(piece, size_bytes);
    return piece;
}

void ed_arena_seal(ed_arena *arena) {
    ED_ASSERT(arena != NULL);
    ED_ASSERT(!arena->sealed);
    arena->sealed = true;
}

void ed_arena_close(ed_arena *arena) {
    ED_ASSERT(arena != NULL);
    ED_ASSERT(arena->memory != NULL);
    // The block goes back to its owner as it came, so that its allocator can write in it.
    ed_memory_allow(arena->memory, arena->size_bytes);
    *arena = (ed_arena){.memory = NULL, .size_bytes = 0, .used_bytes = 0, .sealed = true};
}

bool ed_arena_is_measuring(const ed_arena *arena) {
    ED_ASSERT(arena != NULL);
    ED_ASSERT(arena->used_bytes <= arena->size_bytes);
    return arena->memory == NULL && !arena->sealed;
}

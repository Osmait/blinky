// The memory of the system, with the bytes that are taken.
#include "check.h"
#include "inside.h"

#include "bridge.h"

#include <blinky.h>

#include <stdatomic.h>
#include <stdbool.h>
#include <stddef.h>
#include <stdint.h>
#include <stdio.h>
#include <stdlib.h>
#include <string.h>

#define ALIGNMENT_MAX 4096U
#define BYTES_FIRST 256U

static atomic_uint_fast64_t taken;
static atomic_uint_fast64_t limit = UINT64_MAX;

_Noreturn void blk_bridge_fail(const char *condition, const char *file, uint32_t line) {
    (void)fprintf(stderr, "%s:%u: %s\n", file, (unsigned)line, condition);
    abort();
}

static void failure_write(void *context, const char *condition, const char *file, uint32_t line) {
    (void)context;
    (void)fprintf(stderr, "blinky stops: %s is not so (%s:%u)\n", condition, file, (unsigned)line);
}

void blk_bridge_failures_written(void) {
    blk_failure_handler_set(failure_write, NULL);
}

// Before each block goes where the one of the system starts, as not every system gives an
// alignment.
static void *allocate(void *context, uint64_t size_bytes, uint64_t alignment_bytes) {
    (void)context;
    const uint64_t alignment = alignment_bytes < sizeof(void *) ? sizeof(void *) : alignment_bytes;
    BLK_BRIDGE_CHECK(alignment <= ALIGNMENT_MAX);
    const uint64_t around = alignment + sizeof(void *);
    if (size_bytes > SIZE_MAX - around) return NULL;
    if (atomic_fetch_add(&taken, size_bytes) + size_bytes > atomic_load(&limit)) {
        atomic_fetch_sub(&taken, size_bytes);
        return NULL;
    }
    uint8_t *block = malloc((size_t)(size_bytes + around));
    if (block == NULL) {
        atomic_fetch_sub(&taken, size_bytes);
        return NULL;
    }
    const uintptr_t first = (uintptr_t)block + sizeof(void *);
    const uint64_t past = first % alignment;
    uint8_t *memory = &block[sizeof(void *) + (past == 0 ? 0 : alignment - past)];
    (void)memcpy(&memory[-(ptrdiff_t)sizeof(void *)], &block, sizeof(block));
    return memory;
}

static void release(void *context, void *memory, uint64_t size_bytes, uint64_t alignment_bytes) {
    (void)context;
    (void)alignment_bytes;
    if (memory == NULL) return;
    uint8_t *block = NULL;
    (void)memcpy(&block, (uint8_t *)memory - sizeof(void *), sizeof(block));
    atomic_fetch_sub(&taken, size_bytes);
    free(block);
}

const blk_allocator blk_bridge_allocator = {.allocate = allocate, .release = release};

uint64_t blk_bridge_memory_taken(void) {
    return atomic_load(&taken);
}

void blk_bridge_memory_limit(uint64_t bytes) {
    atomic_store(&limit, bytes);
}

void *blk_bridge_new(uint64_t bytes) {
    void *block = allocate(NULL, bytes, sizeof(uint64_t));
    if (block != NULL) (void)memset(block, 0, (size_t)bytes);
    return block;
}

void blk_bridge_give(void *block, uint64_t bytes) {
    release(NULL, block, bytes, sizeof(uint64_t));
}

bool blk_bridge_bytes_grow(blk_bridge_bytes *self, uint64_t more) {
    if (more <= self->room - self->used) return true;
    if (more > UINT64_MAX / 4U - self->used) return false;
    uint64_t room = self->room == 0 ? BYTES_FIRST : self->room * 2U;
    if (room < self->used + more) room = self->used + more;
    uint8_t *items = allocate(NULL, room, sizeof(uint64_t));
    if (items == NULL) return false;
    if (self->used > 0) (void)memcpy(items, self->items, (size_t)self->used);
    release(NULL, self->items, self->room, sizeof(uint64_t));
    self->items = items;
    self->room = room;
    return true;
}

void blk_bridge_bytes_free(blk_bridge_bytes *self) {
    release(NULL, self->items, self->room, sizeof(uint64_t));
    *self = (blk_bridge_bytes){.used = 0};
}

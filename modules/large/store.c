#include "large/store.h"

#include "base/arena.h"
#include "base/assert.h"
#include "base/memory.h"
#include "blinky.h"

#include <stdalign.h>
#include <stddef.h>
#include <stdint.h>

bk_large_store bk_large_store_create(bk_arena *arena, uint32_t count) {
    BK_ASSERT(count > 0);
    BK_ASSERT(count < BK_LARGE_BLOCK_NONE);
    return (bk_large_store){
        // AddressSanitizer knows the memory by 8 bytes.
        .bytes = bk_arena_take(arena, (uint64_t)count * BK_LARGE_BLOCK_BYTES, 8),
        .next = bk_arena_take(arena, (uint64_t)count * sizeof(uint32_t), alignof(uint32_t)),
        .count = count,
    };
}

void bk_large_store_clear(bk_large_store *store) {
    BK_ASSERT(store->count > 0);
    for (uint32_t index = 0; index < store->count; index += 1) store->next[index] = index + 1U;
    store->next[store->count - 1U] = BK_LARGE_BLOCK_NONE;
    store->free = 0;
    store->free_count = store->count;
    bk_memory_forbid(store->bytes, (uint64_t)store->count * BK_LARGE_BLOCK_BYTES);
    BK_ASSERT(store->free < store->count);
}

static uint8_t *store_at(const bk_large_store *store, uint32_t block) {
    BK_ASSERT(block < store->count);
    return &store->bytes[(uint64_t)block * BK_LARGE_BLOCK_BYTES];
}

uint32_t bk_large_store_write(
    bk_large_store *store, const blk_text *text, uint64_t start, uint32_t bytes) {
    BK_ASSERT(bk_large_store_blocks(bytes) <= store->free_count);
    uint32_t first = BK_LARGE_BLOCK_NONE;
    uint32_t last = BK_LARGE_BLOCK_NONE;
    uint32_t written = 0;
    while (written < bytes) {
        const uint32_t block = store->free;
        const uint32_t left = bytes - written;
        const uint32_t part = left < BK_LARGE_BLOCK_BYTES ? left : BK_LARGE_BLOCK_BYTES;
        uint8_t *bytes_of = store_at(store, block);
        // What is left of the last one has nothing, and nobody may touch it.
        bk_memory_allow(bytes_of, part);
        bk_memory_undefined(bytes_of, part);
        uint64_t copied = 0;
        const blk_result read = blk_text_read(text, start + written, bytes_of, part, &copied);
        BK_ASSERT(read == BLK_OK);
        BK_ASSERT(copied == part);
        store->free = store->next[block];
        store->free_count -= 1U;
        store->next[block] = BK_LARGE_BLOCK_NONE;
        if (last == BK_LARGE_BLOCK_NONE) {
            first = block;
        } else {
            store->next[last] = block;
        }
        last = block;
        written += part;
    }
    return first;
}

void bk_large_store_read(const bk_large_store *store, uint32_t first, uint32_t bytes, uint8_t *to) {
    BK_ASSERT(to != NULL);
    uint32_t block = first;
    uint32_t done = 0;
    while (done < bytes) {
        const uint32_t left = bytes - done;
        const uint32_t part = left < BK_LARGE_BLOCK_BYTES ? left : BK_LARGE_BLOCK_BYTES;
        bk_memory_copy(&to[done], store_at(store, block), part);
        block = store->next[block];
        done += part;
    }
    BK_ASSERT(done == bytes);
}

void bk_large_store_free(bk_large_store *store, uint32_t first) {
    uint32_t block = first;
    while (block != BK_LARGE_BLOCK_NONE) {
        BK_ASSERT(block < store->count);
        BK_ASSERT(store->free_count < store->count);
        const uint32_t next = store->next[block];
        store->next[block] = store->free;
        store->free = block;
        store->free_count += 1U;
        bk_memory_forbid(store_at(store, block), BK_LARGE_BLOCK_BYTES);
        block = next;
    }
}

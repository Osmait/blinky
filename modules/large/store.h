// The text of the pages that somebody edited, while the window is somewhere else. It is cut in
// blocks of 4 KiB, each one with the next one, so there is never a hole of no use.
//
// A block that is needed is always there: an edit is refused when the text that is edited and is in
// the window would not fit here later.
#pragma once

#include "base/arena.h"
#include "blinky.h"

#include <stdbool.h>
#include <stdint.h>

#define BK_LARGE_BLOCK_BYTES 4096U
#define BK_LARGE_BLOCK_NONE UINT32_MAX

typedef struct bk_large_store {
    uint8_t *bytes;
    uint32_t *next;
    uint32_t count;
    uint32_t free; // The first one.
    uint32_t free_count;
} bk_large_store;

bk_large_store bk_large_store_create(bk_arena *arena, uint32_t count);

/// All of them are free.
void bk_large_store_clear(bk_large_store *store);

static inline uint32_t bk_large_store_blocks(uint32_t bytes) {
    return (uint32_t)(((uint64_t)bytes + BK_LARGE_BLOCK_BYTES - 1U) / BK_LARGE_BLOCK_BYTES);
}

/// Copies a part of a text, and answers its first block. BK_LARGE_BLOCK_NONE if it has no bytes.
uint32_t bk_large_store_write(
    bk_large_store *store, const blk_text *text, uint64_t start, uint32_t bytes);

void bk_large_store_read(const bk_large_store *store, uint32_t first, uint32_t bytes, uint8_t *to);

void bk_large_store_free(bk_large_store *store, uint32_t first);

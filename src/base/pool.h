// A fixed number of items of the same size, taken and given back in any order in O(1).
//
// Items are named by index and not by pointer: an index takes 4 bytes, and it can be checked.
#pragma once

#include "base/arena.h"
#include "base/result.h"

#include <stdint.h>

typedef struct bk_pool_options {
    uint32_t item_size_bytes;
    uint32_t item_alignment_bytes; // A power of two that divides the size, as `sizeof` gives.
    uint32_t count_max;
} bk_pool_options;

typedef struct bk_pool {
    uint8_t *items;
    uint32_t *links; // For a free item, the next free one. For one in use, a mark.
    uint32_t item_size_bytes;
    uint32_t count_max;
    uint32_t count_used;
    uint32_t free_first;
} bk_pool;

/// Takes from the arena all the memory that the pool will ever use. While the arena measures, the
/// pool stays empty and cannot be used.
void bk_pool_init(bk_pool *pool, bk_arena *arena, const bk_pool_options *options);

/// Gives an item full of zeros. `BK_LIMIT_REACHED` when all are in use, and then `index_out` does
/// not change.
bk_result bk_pool_acquire(bk_pool *pool, uint32_t *index_out);

/// The item cannot be used any more. Giving back one that is not in use stops the program.
void bk_pool_release(bk_pool *pool, uint32_t index);

/// The pointer is valid until the item is released.
void *bk_pool_item(const bk_pool *pool, uint32_t index);

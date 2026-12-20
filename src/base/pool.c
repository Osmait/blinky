#include "base/pool.h"

#include "base/arena.h"
#include "base/assert.h"
#include "base/memory.h"
#include "base/result.h"

#include <stdalign.h>
#include <stddef.h>
#include <stdint.h>

#define POOL_LINK_NONE UINT32_MAX
#define POOL_LINK_IN_USE (UINT32_MAX - 1U)
#define POOL_COUNT_MAX (UINT32_MAX - 2U)

void bk_pool_init(bk_pool *pool, bk_arena *arena, const bk_pool_options *options) {
    BK_ASSERT(pool != NULL);
    BK_ASSERT(options != NULL);
    BK_ASSERT(options->item_size_bytes > 0);
    BK_ASSERT(options->item_alignment_bytes > 0);
    BK_ASSERT(options->item_size_bytes % options->item_alignment_bytes == 0);
    BK_ASSERT(options->count_max > 0);
    BK_ASSERT(options->count_max <= POOL_COUNT_MAX);

    // Two numbers of 32 bits multiplied always fit in 64.
    const uint64_t items_size_bytes = (uint64_t)options->item_size_bytes * options->count_max;
    const uint64_t links_size_bytes = (uint64_t)sizeof(uint32_t) * options->count_max;
    uint8_t *items = bk_arena_take(arena, items_size_bytes, options->item_alignment_bytes);
    uint32_t *links = bk_arena_take(arena, links_size_bytes, alignof(uint32_t));
    *pool = (bk_pool){.items = NULL};
    if (bk_arena_is_measuring(arena)) return;

    for (uint32_t index = 0; index < options->count_max; index += 1) links[index] = index + 1;
    links[options->count_max - 1] = POOL_LINK_NONE;
    bk_memory_forbid(items, items_size_bytes);
    *pool = (bk_pool){
        .items = items,
        .links = links,
        .item_size_bytes = options->item_size_bytes,
        .count_max = options->count_max,
        .count_used = 0,
        .free_first = 0,
    };
}

bk_result bk_pool_acquire(bk_pool *pool, uint32_t *index_out) {
    BK_ASSERT(pool != NULL);
    BK_ASSERT(pool->items != NULL);
    BK_ASSERT(index_out != NULL);
    BK_ASSERT(pool->count_used <= pool->count_max);
    BK_ASSERT((pool->free_first == POOL_LINK_NONE) == (pool->count_used == pool->count_max));
    if (pool->free_first == POOL_LINK_NONE) return BK_LIMIT_REACHED;

    const uint32_t index = pool->free_first;
    BK_ASSERT(index < pool->count_max);
    BK_ASSERT(pool->links[index] != POOL_LINK_IN_USE);
    pool->free_first = pool->links[index];
    pool->links[index] = POOL_LINK_IN_USE;
    pool->count_used += 1;

    void *item = bk_pool_item(pool, index);
    bk_memory_allow(item, pool->item_size_bytes);
    bk_memory_zero(item, pool->item_size_bytes);
    *index_out = index;
    return BK_OK;
}

void bk_pool_release(bk_pool *pool, uint32_t index) {
    void *item = bk_pool_item(pool, index);
    BK_ASSERT(pool->count_used > 0);
    bk_memory_forbid(item, pool->item_size_bytes);
    pool->links[index] = pool->free_first;
    pool->free_first = index;
    pool->count_used -= 1;
    BK_ASSERT(pool->count_used < pool->count_max);
}

void *bk_pool_item(const bk_pool *pool, uint32_t index) {
    BK_ASSERT(pool != NULL);
    BK_ASSERT(pool->items != NULL);
    BK_ASSERT(index < pool->count_max);
    BK_ASSERT(pool->links[index] == POOL_LINK_IN_USE);
    return pool->items + ((size_t)index * pool->item_size_bytes);
}

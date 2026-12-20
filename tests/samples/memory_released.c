// Breaks a rule on purpose. `cmake/developer.cmake` checks that it is rejected.
// An item is used after it was given back to its pool.
#include "base/arena.h"
#include "base/pool.h"
#include "base/result.h"

#include <stdalign.h>
#include <stdint.h>

int main(void) {
    static alignas(BLK_ARENA_ALIGNMENT_BYTES_MAX) uint8_t block[256];
    blk_arena arena = blk_arena_open(block, sizeof(block));
    blk_pool pool;
    blk_pool_init(&pool, &arena,
        &(blk_pool_options){.item_size_bytes = 8, .item_alignment_bytes = 8, .count_max = 2});
    uint32_t index = 0;
    if (blk_pool_acquire(&pool, &index) != BLK_OK) return 1;
    const volatile uint8_t *item = blk_pool_item(&pool, index);
    blk_pool_release(&pool, index);
    return item[0];
}

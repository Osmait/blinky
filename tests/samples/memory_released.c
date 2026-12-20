// Breaks a rule on purpose. `cmake/developer.cmake` checks that it is rejected.
// An item is used after it was given back to its pool.
#include "base/arena.h"
#include "base/pool.h"
#include "base/result.h"

#include <stdalign.h>
#include <stdint.h>

int main(void) {
    static alignas(BK_ARENA_ALIGNMENT_BYTES_MAX) uint8_t block[256];
    bk_arena arena = bk_arena_open(block, sizeof(block));
    bk_pool pool;
    bk_pool_init(&pool, &arena,
        &(bk_pool_options){.item_size_bytes = 8, .item_alignment_bytes = 8, .count_max = 2});
    uint32_t index = 0;
    if (bk_pool_acquire(&pool, &index) != BK_OK) return 1;
    const volatile uint8_t *item = bk_pool_item(&pool, index);
    bk_pool_release(&pool, index);
    return item[0];
}

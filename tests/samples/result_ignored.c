// Breaks a rule on purpose. `cmake/developer.cmake` checks that it is rejected.
#include "base/pool.h"

#include <stdint.h>

void sample_acquire(blk_pool *pool);

void sample_acquire(blk_pool *pool) {
    uint32_t index = 0;
    blk_pool_acquire(pool, &index);
}

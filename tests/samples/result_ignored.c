// Breaks a rule on purpose. `cmake/developer.cmake` checks that it is rejected.
#include "base/pool.h"

#include <stdint.h>

void sample_acquire(bk_pool *pool);

void sample_acquire(bk_pool *pool) {
    uint32_t index = 0;
    bk_pool_acquire(pool, &index);
}

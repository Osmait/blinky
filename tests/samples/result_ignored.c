// Breaks a rule on purpose. `cmake/developer.cmake` checks that it is rejected.
#include "base/pool.h"

#include <stdint.h>

void sample_acquire(ed_pool *pool);

void sample_acquire(ed_pool *pool) {
    uint32_t index = 0;
    ed_pool_acquire(pool, &index);
}

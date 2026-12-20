// Breaks a rule on purpose. `cmake/developer.cmake` checks that it is rejected.
// `uint32_t` arrives through another header.
#include "base/pool.h"

uint32_t sample_count(const bk_pool *pool);

uint32_t sample_count(const bk_pool *pool) {
    return pool->count_used;
}

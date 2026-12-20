// Breaks a rule on purpose. `cmake/developer.cmake` checks that it is rejected.
#include <stdint.h>

void *sample_allocate(uint32_t size_bytes);
void *blk_sample_create(void);

void *blk_sample_create(void) {
    return sample_allocate(16);
}

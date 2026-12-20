// Breaks a rule on purpose. `cmake/developer.cmake` checks that it is rejected.
#include <stdint.h>

void *sample_allocate(uint32_t size_bytes);
void *bk_sample_create(void);

void *bk_sample_create(void) {
    return sample_allocate(16);
}

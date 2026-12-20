// Breaks a rule on purpose. `cmake/developer.cmake` checks that it is rejected.
#include <stdint.h>

uint32_t blk_sample_next(void);

static uint32_t sample_counter;

uint32_t blk_sample_next(void) {
    sample_counter += 1;
    return sample_counter;
}

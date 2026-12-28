// Breaks a rule on purpose. `cmake/contents.cmake` checks that it is rejected.
#include <stdint.h>

uint32_t sample_one(void);

uint32_t sample_one(void) {
    return 1;
}

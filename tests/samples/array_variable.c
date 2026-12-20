// Breaks a rule on purpose. `cmake/developer.cmake` checks that it is rejected.
#include <stdint.h>

uint8_t sample_last(uint32_t count);

uint8_t sample_last(uint32_t count) {
    uint8_t letters[count];
    letters[count - 1] = 0;
    return letters[count - 1];
}

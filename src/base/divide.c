#include "base/divide.h"

#include "base/assert.h"

#include <stdint.h>

bk_divided bk_divide(uint64_t number, uint64_t by) {
    BK_ASSERT(by > 0);
    BK_ASSERT(by <= INT64_MAX);
    if (number <= UINT32_MAX && by <= UINT32_MAX) {
        const uint32_t small = (uint32_t)number;
        const uint32_t small_by = (uint32_t)by;
        return (bk_divided){.whole = small / small_by, .rest = small % small_by};
    }
    // A bit at a time.
    bk_divided divided = {.whole = 0};
    for (uint32_t bit = 64; bit > 0; bit -= 1U) {
        divided.rest = (divided.rest << 1U) | ((number >> (bit - 1U)) & 1U);
        divided.whole <<= 1U;
        if (divided.rest < by) continue;
        divided.rest -= by;
        divided.whole |= 1U;
    }
    BK_ASSERT(divided.rest < by);
    return divided;
}

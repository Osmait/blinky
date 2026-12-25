// The part of `blinky.h` that says which library is running, and what a result is called.
#include "blinky.h"

#include "base/assert.h"

#include <stddef.h>
#include <stdint.h>

uint32_t blk_version(void) {
    const uint32_t version = BLK_VERSION;
    // Each number has three digits, so they do not mix.
    BK_ASSERT(version / 1000U % 1000U == BLK_VERSION_MINOR);
    BK_ASSERT(version % 1000U == BLK_VERSION_PATCH);
    return version;
}

#define NAME(result) [-(result)] = #result

const char *blk_result_name(blk_result result) {
    // The letters and not pointers to them, which are written when the library is loaded.
    static const char names[][32] = {
        NAME(BLK_OK),
        NAME(BLK_LIMIT_REACHED),
        NAME(BLK_INVALID),
        NAME(BLK_SNAPSHOT_HOLDS_MEMORY),
        NAME(BLK_NOTHING_TO_DO),
        NAME(BLK_OUT_OF_MEMORY),
        NAME(BLK_BUSY),
        NAME(BLK_NEEDS_TOKENS),
        NAME(BLK_UNSUPPORTED),
        NAME(BLK_NEEDS_WIDTHS),
    };
    const uint32_t count = sizeof(names) / sizeof(names[0]);
    // Also for the smallest number, which has no positive one.
    const uint32_t at = 0U - (uint32_t)result;
    if (at >= count) return "unknown";
    BK_ASSERT(result <= BLK_OK);
    BK_ASSERT(names[at][0] == 'B');
    return names[at];
}

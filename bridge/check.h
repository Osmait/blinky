// What a layer over the bridge has to do right, checked in every build.
#pragma once

#include <stdint.h>

/// Says what is wrong and stops the program.
_Noreturn void blk_bridge_fail(const char *condition, const char *file, uint32_t line);

#define BLK_BRIDGE_CHECK(condition)                                                                \
    ((condition) ? (void)0 : blk_bridge_fail(#condition, __FILE__, (uint32_t)__LINE__))

// How large each struct with `size` of `blinky_treesitter.h` was in its first version, as
// `base/app_structs.h` has the ones of `blinky.h`.
#pragma once

#define BLK_UNSTABLE
#include "blinky_treesitter.h"

#include "base/app_struct.h"
#include "base/assert.h"

#include <stdbool.h>
#include <stddef.h>
#include <stdint.h>

// NOLINTNEXTLINE(bugprone-sizeof-expression): its last field is a pointer.
BK_APP_STRUCT(ts_language_options, context, 40)
BK_APP_STRUCT(ts_parse_options, steps_max, 24)
BK_APP_STRUCT(ts_parse_info, has_tree, 16)

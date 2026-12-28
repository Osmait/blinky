// The structs with `size` of `blinky_together.h`. `base/app_struct.h` says how they are read.
#pragma once

#include "base/app_struct.h"

#include "blinky_together.h"

BK_APP_STRUCT(together_limits, selections_max, 40)
BK_APP_STRUCT(together_options, person, 64)
BK_APP_STRUCT_GROWN(together_info, reserved_bytes, 80, reserved)
BK_APP_STRUCT(together_answer, missing_bytes, 32)
BK_APP_STRUCT(together_cursors, name_bytes, 32)
BK_APP_STRUCT(together_present, selections, 32)

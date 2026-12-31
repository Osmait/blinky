// The structs with `size` of `blinky_vim.h`. `base/app_struct.h` says how they are read.
#pragma once

#include "base/app_struct.h"

#include "blinky_vim.h"

BK_APP_STRUCT(vim_options, allocator, 88)
BK_APP_STRUCT(vim_state, missing_bytes, 128)
BK_APP_STRUCT_GROWN(vim_event, missing_bytes, 120, column)
BK_APP_STRUCT_GROWN(vim_reply, message, 48, reserved_more)

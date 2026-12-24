// The structs with `size` of `blinky_vim.h`. `base/app_struct.h` says how they are read.
#pragma once

#include "base/app_struct.h"

#include "blinky_vim.h"

BK_APP_STRUCT(vim_options, allocator, 88)
BK_APP_STRUCT(vim_state, reserved, 120)
BK_APP_STRUCT(vim_event, text, 112)
BK_APP_STRUCT(vim_reply, message, 48)

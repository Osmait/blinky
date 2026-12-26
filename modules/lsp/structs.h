// How large each struct with `size` of `blinky_lsp.h` was in its first version, as
// `base/app_structs.h` has the ones of `blinky.h`.
#pragma once

#define BLK_UNSTABLE
#include "blinky_lsp.h"

#include "base/app_struct.h"
#include "base/assert.h"

#include <stdbool.h>
#include <stddef.h>
#include <stdint.h>

BK_APP_STRUCT_GROWN(lsp_options, allocator, 56, reserved)
BK_APP_STRUCT(lsp_event, message, 64)
BK_APP_STRUCT_GROWN(lsp_start, locale, 112, experimental_json)
BK_APP_STRUCT(lsp_notebook, type, 48)
BK_APP_STRUCT(lsp_cells_change, reserved, 32)
BK_APP_STRUCT(lsp_question, tag, 88)
BK_APP_STRUCT(lsp_value, text, 40)
BK_APP_STRUCT(lsp_signatures, reserved, 24)

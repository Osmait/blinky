// What the public functions share.
#pragma once

#include "blinky.h"
#include "vim/scratch.h"
#include "vim/structs.h"

#include <stdbool.h>
#include <stdint.h>

/// The window of a number, or NULL.
bk_vim_window *bk_vim_call_window(struct blk_vim *vim, uint32_t number);

/// A text of the app. False if it is not one, or it is larger than what can be read.
bool bk_vim_call_text(blk_piece piece, uint32_t bytes_max, bk_vim_text *text);

/// The editor and the events are as the engine left them. It is the answer of the call.
blk_result bk_vim_call_end(bk_vim_window *window);

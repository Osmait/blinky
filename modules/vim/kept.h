// Texts that stay from one key to the next, each one in a room of its own that never grows.
#pragma once

#include "vim/scratch.h"
#include "vim/structs.h"

#include <stdbool.h>
#include <stdint.h>

bk_vim_text bk_vim_kept_text(const bk_vim_kept *kept);

/// False if it does not fit, and then the text is as it was.
bool bk_vim_kept_set(bk_vim_kept *kept, bk_vim_text text);
bool bk_vim_kept_add(bk_vim_kept *kept, bk_vim_text text);

/// Puts a text in the place of the bytes from `start` up to `end`.
bool bk_vim_kept_change(bk_vim_kept *kept, uint32_t start, uint32_t end, bk_vim_text text);

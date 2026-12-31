// The commands of Vim that write in the text, for the tests of what refuses them.
#pragma once

#include "vim_world.h"

#include <stdint.h>

#define VIM_WRITERS 149U

/// Each one writes in the world of `vim_writers_open`. The last ones come from a macro or a line.
extern const char *const vim_writers[VIM_WRITERS];

/// A world with something in the registers, a pattern, a change that `.` would do again, and one
/// that was taken back.
void vim_writers_open(vim_world *world, blk_piece text, uint64_t cursor);

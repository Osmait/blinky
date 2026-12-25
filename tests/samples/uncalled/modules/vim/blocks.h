// Breaks a rule on purpose. `cmake/developer.cmake` checks that it is rejected.
// Nobody calls the function of a module.
#pragma once

#include <stdint.h>

uint32_t bk_vim_block_last(uint32_t row);

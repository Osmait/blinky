// Breaks a rule on purpose. `cmake/developer.cmake` checks that it is rejected.
// Nobody calls the second function, although a comment names bk_lines_last().
#pragma once

#include <stdint.h>

uint32_t bk_lines_first(uint32_t line);
uint32_t bk_lines_last(uint32_t line);

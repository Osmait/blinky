// Breaks a rule on purpose. `cmake/developer.cmake` checks that it is rejected.
#include "text/lines.h"

#include <stdint.h>

uint32_t bk_lines_first(uint32_t line) {
    return line == 0 ? 0 : bk_lines_first(0);
}

uint32_t bk_lines_last(uint32_t line) {
    return line;
}

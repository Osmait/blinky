// Breaks a rule on purpose. `cmake/developer.cmake` checks that it is rejected.
#include "vim/blocks.h"

#include <stdint.h>

uint32_t bk_vim_block_last(uint32_t row) {
    return row;
}

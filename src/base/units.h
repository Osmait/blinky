// Places in a text, each one with its own type, so that using one for another does not compile.
// They all count from zero.
#pragma once

#include <stdint.h>

typedef struct blk_byte {
    uint32_t at;
} blk_byte;

typedef struct blk_line {
    uint32_t at;
} blk_line;

/// Of UTF-16, as the LSP and Monaco count.
typedef struct blk_unit {
    uint32_t at;
} blk_unit;

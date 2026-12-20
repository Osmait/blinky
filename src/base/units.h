// Places in a text, each one with its own type, so that using one for another does not compile.
// They all count from zero.
#pragma once

#include <stdint.h>

typedef struct bk_byte {
    uint32_t at;
} bk_byte;

typedef struct bk_line {
    uint32_t at;
} bk_line;

/// Of UTF-16, as the LSP and Monaco count.
typedef struct bk_unit {
    uint32_t at;
} bk_unit;

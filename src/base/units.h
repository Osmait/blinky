// Places in a text, each one with its own type, so that using one for another does not compile.
// They all count from zero.
#pragma once

#include <stdint.h>

typedef struct ed_byte {
    uint32_t at;
} ed_byte;

typedef struct ed_line {
    uint32_t at;
} ed_line;

/// Of UTF-16, as the LSP and Monaco count.
typedef struct ed_unit {
    uint32_t at;
} ed_unit;

// Dividing numbers of 64 bits. In a machine of 32 bits, `/` with them calls a function that is not
// of the library.
#pragma once

#include <stdint.h>

typedef struct bk_divided {
    uint64_t whole;
    uint64_t rest;
} bk_divided;

/// `by` is not zero, and at most `INT64_MAX`.
bk_divided bk_divide(uint64_t number, uint64_t by);

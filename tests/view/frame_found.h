// Inputs of the fuzzer of frames that once failed.
#pragma once

#include <stdint.h>

#define FRAME_FOUND_COUNT 1U

typedef struct frame_found {
    const uint8_t *bytes;
    uint32_t size;
} frame_found;

extern const frame_found frame_found_inputs[FRAME_FOUND_COUNT];

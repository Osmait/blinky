// Inputs of the fuzzer of documents that once failed.
#pragma once

#include <stdint.h>

#define DOCUMENT_FOUND_COUNT 4U

typedef struct document_found {
    const uint8_t *bytes;
    uint32_t size;
} document_found;

extern const document_found document_found_inputs[DOCUMENT_FOUND_COUNT];

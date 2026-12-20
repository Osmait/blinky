// Looks for bytes in a text, many places at once.
#pragma once

#include <stdint.h>

/// Two bytes of a pattern, and how far one is from the other.
typedef struct blk_byte_pair {
    uint32_t distance;
    uint8_t first;
    uint8_t last;
} blk_byte_pair;

/// The first of `count` places that has both bytes, or `count`. It reads `count` bytes and
/// `distance` more.
uint32_t blk_bytes_find_pair(const uint8_t *text, uint32_t count, const blk_byte_pair *pair);

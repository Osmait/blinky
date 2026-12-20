// Looks for bytes in a text, many places at once.
#pragma once

#include <stdint.h>

#define BLK_BYTE_WAYS_MAX 4U

/// Two bytes, and how far one is from the other. Each one may be any of a few.
typedef struct blk_byte_pair {
    uint32_t distance;
    uint32_t ways; // How many there are of each one: 1, 2 or 4. Repeating one is fine.
    uint8_t first[BLK_BYTE_WAYS_MAX];
    uint8_t last[BLK_BYTE_WAYS_MAX];
} blk_byte_pair;

/// The first of `count` places that has both bytes, or `count`. It reads `count` bytes and
/// `distance` more.
uint32_t blk_bytes_find_pair(const uint8_t *text, uint32_t count, const blk_byte_pair *pair);

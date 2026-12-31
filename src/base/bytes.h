// What a byte is, and looking for some in a text, many places at once.
#pragma once

#include <stdbool.h>
#include <stdint.h>

#define BK_BYTE_WAYS_MAX 4U

// Whether `\w` of JavaScript has a letter, without the flag `u`: only ASCII.
static inline bool bk_byte_is_word(uint32_t point) {
    const uint32_t small = point | 0x20U;
    return (point >= '0' && point <= '9') || (small >= 'a' && small <= 'z') || point == '_';
}

/// The small letter of a capital of ASCII, or the same byte.
static inline uint8_t bk_byte_lower(uint8_t byte) {
    return byte >= 'A' && byte <= 'Z' ? (uint8_t)(byte + 32U) : byte;
}

#define BK_BYTE_NOT_HEX 16U

/// The value of a hexadecimal digit, in any case, or `BK_BYTE_NOT_HEX`.
static inline uint32_t bk_byte_hex(uint8_t byte) {
    if (byte >= '0' && byte <= '9') return byte - (uint32_t)'0';
    const uint32_t small = byte | 0x20U;
    return small >= 'a' && small <= 'f' ? small - (uint32_t)'a' + 10U : BK_BYTE_NOT_HEX;
}

/// The place of the lowest bit that is one. There has to be one. In 32 bits gcc may call a function
/// of its own library to look at 64 of them, and an app may not have that library.
static inline uint32_t bk_bits_first(uint64_t bits) {
    if (sizeof(void *) == sizeof(uint64_t)) return (uint32_t)__builtin_ctzll(bits);
    const uint32_t low = (uint32_t)bits;
    if (low != 0) return (uint32_t)__builtin_ctz(low);
    return 32U + (uint32_t)__builtin_ctz((uint32_t)(bits >> 32U));
}

/// Two bytes, and how far one is from the other. Each one may be any of a few.
typedef struct bk_byte_pair {
    uint32_t distance;
    uint32_t ways; // How many there are of each one: 1, 2 or 4. Repeating one is fine.
    uint8_t first[BK_BYTE_WAYS_MAX];
    uint8_t last[BK_BYTE_WAYS_MAX];
} bk_byte_pair;

/// Whether a byte is one of the four ways.
bool bk_bytes_have(const uint8_t ways[BK_BYTE_WAYS_MAX], uint8_t byte);

/// The first of `count` places that has both bytes, or `count`. It reads `count` bytes and
/// `distance` more.
uint32_t bk_bytes_find_pair(const uint8_t *text, uint32_t count, const bk_byte_pair *pair);

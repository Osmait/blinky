#include "base/bytes.h"

#include "base/assert.h"

#include <stdbool.h>
#include <stddef.h>
#include <stdint.h>

#define VECTOR_BYTES 16U
#define ROUND_VECTORS 4U
#define ROUND_BYTES (ROUND_VECTORS * VECTOR_BYTES)

typedef uint8_t bytes_lanes __attribute__((vector_size(VECTOR_BYTES)));
typedef uint64_t bytes_words __attribute__((vector_size(VECTOR_BYTES)));

static inline bytes_lanes bytes_load(const uint8_t *text) {
    bytes_lanes loaded;
    __builtin_memcpy(&loaded, text, sizeof(loaded));
    return loaded;
}

static bool pair_is_at(const uint8_t *text, const blk_byte_pair *pair) {
    BLK_ASSERT(text != NULL);
    BLK_ASSERT(pair->distance <= UINT32_MAX / 2U);
    return text[0] == pair->first && text[pair->distance] == pair->last;
}

// Whether any of the next `ROUND_BYTES` places has both bytes.
static inline bool pair_is_near(
    const uint8_t *text, uint32_t distance, bytes_lanes first, bytes_lanes last) {
    BLK_ASSERT(text != NULL);
    bytes_lanes found = {0};
    for (uint32_t at = 0; at < ROUND_BYTES; at += VECTOR_BYTES) {
        const bytes_lanes left = (bytes_lanes)(bytes_load(&text[at]) == first);
        const bytes_lanes right = (bytes_lanes)(bytes_load(&text[(size_t)at + distance]) == last);
        found |= left & right;
    }
    const bytes_words words = (bytes_words)found;
    return (words[0] | words[1]) != 0;
}

uint32_t blk_bytes_find_pair(const uint8_t *text, uint32_t count, const blk_byte_pair *pair) {
    BLK_ASSERT(text != NULL || count == 0);
    BLK_ASSERT(count <= UINT32_MAX - ROUND_BYTES);
    BLK_ASSERT(pair != NULL);
    const bytes_lanes first = (bytes_lanes){0} + pair->first;
    const bytes_lanes last = (bytes_lanes){0} + pair->last;
    uint32_t at = 0;
    while (count - at >= ROUND_BYTES) {
        if (pair_is_near(&text[at], pair->distance, first, last)) break;
        at += ROUND_BYTES;
    }
    // Here there is one in the next places, or there are few places left.
    while (at < count && !pair_is_at(&text[at], pair)) at += 1;
    BLK_ASSERT(at <= count);
    BLK_ASSERT(at == count || pair_is_at(&text[at], pair));
    return at;
}

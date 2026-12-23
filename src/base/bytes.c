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

static bool byte_is_any(const uint8_t *ways, uint32_t count, uint8_t byte) {
    BK_ASSERT(count > 0);
    BK_ASSERT(count <= BK_BYTE_WAYS_MAX);
    for (uint32_t way = 0; way < count; way += 1) {
        if (ways[way] == byte) return true;
    }
    return false;
}

bool bk_bytes_have(const uint8_t ways[BK_BYTE_WAYS_MAX], uint8_t byte) {
    BK_ASSERT(ways != NULL);
    BK_ASSERT(BK_BYTE_WAYS_MAX == 4);
    return byte_is_any(ways, BK_BYTE_WAYS_MAX, byte);
}

static bool pair_is_at(const uint8_t *text, const bk_byte_pair *pair) {
    BK_ASSERT(text != NULL);
    BK_ASSERT(pair->distance <= UINT32_MAX / 2U);
    return byte_is_any(pair->first, pair->ways, text[0]) &&
           byte_is_any(pair->last, pair->ways, text[pair->distance]);
}

static inline bool lanes_have_any(bytes_lanes lanes) {
    const bytes_words words = (bytes_words)lanes;
    return (words[0] | words[1]) != 0;
}

static inline bytes_lanes lanes_are_any(
    bytes_lanes loaded, const bytes_lanes *ways, uint32_t count) {
    BK_ASSERT(count > 0);
    BK_ASSERT(count <= BK_BYTE_WAYS_MAX);
    bytes_lanes found = (bytes_lanes)(loaded == ways[0]);
    for (uint32_t way = 1; way < count; way += 1) found |= (bytes_lanes)(loaded == ways[way]);
    return found;
}

// The first lane that is true. There has to be one.
static uint32_t lanes_first(bytes_lanes found) {
    _Static_assert(__BYTE_ORDER__ == __ORDER_LITTLE_ENDIAN__, "the first lane is the lowest byte");
    const bytes_words words = (bytes_words)found;
    BK_ASSERT((words[0] | words[1]) != 0);
    const uint32_t word = words[0] != 0 ? 0 : 1;
    const uint32_t lane = (word * 8U) + ((uint32_t)__builtin_ctzll(words[word]) / 8U);
    BK_ASSERT(lane < VECTOR_BYTES);
    return lane;
}

// The first place that has the pair, or the first one that is not in a whole round. Each caller
// gives `ways` as a constant, so that the compiler makes a loop for each one.
static inline __attribute__((always_inline)) uint32_t pair_find(
    const uint8_t *text, uint32_t count, const bk_byte_pair *pair, uint32_t ways) {
    BK_ASSERT(ways == pair->ways);
    bytes_lanes first[BK_BYTE_WAYS_MAX];
    bytes_lanes last[BK_BYTE_WAYS_MAX];
    for (uint32_t way = 0; way < ways; way += 1) {
        first[way] = (bytes_lanes){0} + pair->first[way];
        last[way] = (bytes_lanes){0} + pair->last[way];
    }
    uint32_t at = 0;
    for (; count - at >= ROUND_BYTES; at += ROUND_BYTES) {
        bytes_lanes found[ROUND_VECTORS];
        for (uint32_t index = 0; index < ROUND_VECTORS; index += 1) {
            const uint8_t *place = &text[(size_t)at + ((size_t)index * VECTOR_BYTES)];
            found[index] = lanes_are_any(bytes_load(place), first, ways) &
                           lanes_are_any(bytes_load(&place[pair->distance]), last, ways);
        }
        if (!lanes_have_any(found[0] | found[1] | found[2] | found[3])) continue;
        uint32_t index = 0;
        while (!lanes_have_any(found[index])) index += 1;
        return at + (index * VECTOR_BYTES) + lanes_first(found[index]);
    }
    BK_ASSERT(at <= count);
    return at;
}

uint32_t bk_bytes_find_pair(const uint8_t *text, uint32_t count, const bk_byte_pair *pair) {
    BK_ASSERT(text != NULL || count == 0);
    BK_ASSERT(count <= UINT32_MAX - ROUND_BYTES);
    BK_ASSERT(pair != NULL);
    BK_ASSERT(pair->ways == 1 || pair->ways == 2 || pair->ways == 4);
    uint32_t at = 0;
    if (pair->ways == 1) {
        at = pair_find(text, count, pair, 1);
    } else if (pair->ways == 2) {
        at = pair_find(text, count, pair, 2);
    } else {
        at = pair_find(text, count, pair, 4);
    }
    // It is already there, or there are few places left.
    while (at < count && !pair_is_at(&text[at], pair)) at += 1;
    BK_ASSERT(at <= count);
    BK_ASSERT(at == count || pair_is_at(&text[at], pair));
    return at;
}

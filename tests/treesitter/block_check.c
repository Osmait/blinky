// The memory of a block is read here as `block.c` writes it, and apart from its code.
#include "block_check.h"

#include "treesitter/block.h"

#include "test.h"

#include <stdint.h>

#define HEADER_BYTES 8U
#define CHUNK_BYTES_MIN 16U
#define IN_USE 1U
#define SIZE_MASK (~(TS_BLOCK_ALIGNMENT_BYTES - 1U))

#if defined(__SANITIZE_ADDRESS__)
#define CHECK_ADDRESSES
#elif defined(__has_feature)
#if __has_feature(address_sanitizer)
#define CHECK_ADDRESSES
#endif
#endif

// The headers are poisoned, so that nobody else touches them.
#ifdef CHECK_ADDRESSES
#define UNCHECKED __attribute__((no_sanitize("address")))
#else
#define UNCHECKED
#endif

typedef struct check_header {
    uint32_t size_and_use;
    uint32_t before; // The size of the one before, or zero in the first one.
    uint32_t next;   // Of the same shelf. Only in a free one.
} check_header;

static const check_header *check_chunk(const bk_ts_block *block, uint32_t place) {
    const void *header = block->memory + place;
    return header;
}

UNCHECKED void block_check(const bk_ts_block *block) {
    const uint32_t last = block->size_bytes - HEADER_BYTES;
    uint32_t place = HEADER_BYTES;
    uint32_t before = 0;
    uint32_t used = 0;
    uint32_t free = 0;
    while (place < last) {
        const check_header *own = check_chunk(block, place);
        const uint32_t size = own->size_and_use & SIZE_MASK;
        TEST_CHECK(size >= CHUNK_BYTES_MIN);
        TEST_CHECK(own->before == before);
        if ((own->size_and_use & IN_USE) != 0) used += size;
        if ((own->size_and_use & IN_USE) == 0) free += size;
        before = size;
        place += size;
    }
    TEST_CHECK(place == last);
    TEST_CHECK(check_chunk(block, last)->before == before);
    TEST_CHECK(used == block->used_bytes);
    uint32_t listed = 0;
    for (uint32_t at = 0; at < TS_BLOCK_LEVELS * TS_BLOCK_SHELVES; at += 1) {
        const uint32_t level = at / TS_BLOCK_SHELVES;
        const uint32_t shelf = at % TS_BLOCK_SHELVES;
        uint32_t own = block->free[level][shelf];
        TEST_CHECK((own != 0) == ((block->shelves[level] >> shelf & 1U) != 0));
        for (; own != 0; own = check_chunk(block, own)->next) {
            listed += check_chunk(block, own)->size_and_use;
        }
    }
    TEST_CHECK(listed == free);
}

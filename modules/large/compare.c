#include "large/compare.h"

#include "base/assert.h"
#include "base/pieces.h"
#include "blinky.h"

#include <stdbool.h>
#include <stddef.h>
#include <stdint.h>

#define COMPARE_BYTES 256U

// Some bytes in a row.
typedef struct compare_bytes {
    const uint8_t *text;
    uint64_t count;
} compare_bytes;

static uint64_t compare_least(uint64_t one, uint64_t other) {
    return one < other ? one : other;
}

static compare_bytes compare_chunk(const blk_text *text, uint64_t at) {
    compare_bytes chunk = {.text = NULL};
    const blk_result read = blk_text_chunk(text, at, &chunk.text, &chunk.count);
    BK_ASSERT(read == BLK_OK);
    return chunk;
}

// How many bytes are equal from the start.
static uint64_t compare_start(const blk_text *one, const blk_text *other, uint64_t bytes) {
    uint64_t at = 0;
    while (at < bytes) {
        const compare_bytes here = compare_chunk(one, at);
        const compare_bytes there = compare_chunk(other, at);
        const uint64_t count = compare_least(bytes - at, compare_least(here.count, there.count));
        BK_ASSERT(count > 0);
        for (uint64_t index = 0; here.text != there.text && index < count; index += 1) {
            if (here.text[index] != there.text[index]) return at + index;
        }
        at += count;
    }
    return at;
}

static void compare_read(const blk_text *text, uint64_t at, uint64_t bytes, uint8_t *to) {
    uint64_t copied = 0;
    const blk_result read = blk_text_read(text, at, to, bytes, &copied);
    BK_ASSERT(read == BLK_OK);
    BK_ASSERT(copied == bytes);
}

// How many are equal from the end, `bytes` at most.
static uint64_t compare_end(const blk_text *one, const blk_text *other, uint64_t bytes) {
    const uint64_t one_end = blk_text_end(one).byte;
    const uint64_t other_end = blk_text_end(other).byte;
    BK_ASSERT(bytes <= one_end);
    BK_ASSERT(bytes <= other_end);
    uint8_t here[COMPARE_BYTES];
    uint8_t there[COMPARE_BYTES];
    uint64_t same = 0;
    while (same < bytes) {
        const uint64_t count = compare_least(bytes - same, COMPARE_BYTES);
        compare_read(one, one_end - same - count, count, here);
        compare_read(other, other_end - same - count, count, there);
        for (uint64_t index = count; index > 0; index -= 1) {
            if (here[index - 1U] != there[index - 1U]) return same + (count - index);
        }
        same += count;
    }
    return same;
}

static bool compare_is_letter(const blk_text *text, uint64_t byte) {
    blk_place place = {.byte = 0};
    return blk_text_place(text, byte, &place) == BLK_OK;
}

bk_piece bk_large_compare(const blk_text *old_text, const blk_text *new_text) {
    const uint64_t old_end = blk_text_end(old_text).byte;
    const uint64_t new_end = blk_text_end(new_text).byte;
    BK_ASSERT(old_end <= UINT32_MAX);
    BK_ASSERT(new_end <= UINT32_MAX);
    const uint64_t most = compare_least(old_end, new_end);
    uint64_t start = compare_start(old_text, new_text, most);
    while (!compare_is_letter(old_text, start) || !compare_is_letter(new_text, start)) start -= 1;
    uint64_t end = compare_end(old_text, new_text, most - start);
    // The bytes from there on are the same, so it starts a letter in both or in none.
    while (!compare_is_letter(new_text, new_end - end)) end -= 1;
    BK_ASSERT(start + end <= most);
    return (bk_piece){
        .start_old = (uint32_t)start,
        .end_old = (uint32_t)(old_end - end),
        .start_new = (uint32_t)start,
        .end_new = (uint32_t)(new_end - end),
    };
}

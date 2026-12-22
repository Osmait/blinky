#include "text/reader.h"

#include "base/assert.h"
#include "base/memory.h"
#include "base/tree.h"
#include "base/tree_nodes.h"
#include "base/units.h"
#include "base/utf8.h"
#include "text/blocks.h"

#include <stdbool.h>
#include <stdint.h>

bk_tree_sums bk_reader_end(const bk_reader *reader) {
    BK_ASSERT(reader->nodes != NULL);
    BK_ASSERT(reader->places.of != NULL);
    return bk_tree_total(reader->nodes, reader->root);
}

// Reading looks at it all the time, and needs no other sum.
static uint32_t reader_bytes(const bk_reader *reader) {
    BK_ASSERT(reader->nodes != NULL);
    _Static_assert(BK_SUM_BYTES == 0, "the size of an item is its bytes");
    return bk_tree_size(reader->nodes, reader->root);
}

bk_chunk bk_reader_chunk_after(const bk_reader *reader, bk_byte place) {
    const uint32_t byte = place.at;
    const uint32_t size_bytes = reader_bytes(reader);
    BK_ASSERT(byte <= size_bytes);
    if (byte == size_bytes) return (bk_chunk){.text = NULL, .size_bytes = 0};
    const bk_tree_spot spot = bk_tree_find_spot(reader->nodes, reader->root, byte, false);
    const uint32_t inside = byte - spot.start;
    BK_ASSERT(inside < spot.size);
    return (bk_chunk){
        .text = bk_block_letters(&reader->places, spot.slot + inside),
        .size_bytes = spot.size - inside,
    };
}

bk_chunk bk_reader_chunk_before(const bk_reader *reader, bk_byte place) {
    const uint32_t byte = place.at;
    BK_ASSERT(byte <= reader_bytes(reader));
    if (byte == 0) return (bk_chunk){.text = NULL, .size_bytes = 0};
    const bk_tree_spot spot = bk_tree_find_spot(reader->nodes, reader->root, byte, true);
    BK_ASSERT(spot.start < byte);
    BK_ASSERT(byte - spot.start <= spot.size);
    return (bk_chunk){
        .text = bk_block_letters(&reader->places, spot.slot),
        .size_bytes = byte - spot.start,
    };
}

bool bk_reader_is_place(const bk_reader *reader, uint64_t byte) {
    BK_ASSERT(reader->nodes != NULL);
    const uint32_t size_bytes = reader_bytes(reader);
    if (byte > size_bytes) return false;
    if (byte == 0 || byte == size_bytes) return true;
    const bk_tree_spot spot = bk_tree_find_spot(reader->nodes, reader->root, (uint32_t)byte, false);
    const uint32_t inside = (uint32_t)byte - spot.start;
    BK_ASSERT(inside < spot.size);
    return !bk_utf8_is_tail(*bk_block_letters(&reader->places, spot.slot + inside));
}

bk_tree_sums bk_reader_place(const bk_reader *reader, bk_byte place) {
    const uint32_t byte = place.at;
    BK_ASSERT(byte <= reader_bytes(reader));
    if (byte == 0) return (bk_tree_sums){.of = {0}};
    const bk_tree_goal goal = {.sum = BK_SUM_BYTES, .target = byte, .ends_inside = true};
    const bk_tree_found found = bk_tree_find(reader->nodes, reader->root, &goal);
    const uint32_t inside = byte - found.before.of[BK_SUM_BYTES];
    BK_ASSERT(inside > 0);
    if (inside == found.item.sums.of[BK_SUM_BYTES]) {
        return bk_tree_sums_add(&found.before, &found.item.sums);
    }
    BK_ASSERT(!bk_utf8_is_tail(*bk_block_letters(&reader->places, found.item.slot + inside)));
    const bk_tree_sums part = bk_block_sums(&reader->places, found.item.slot, inside);
    return bk_tree_sums_add(&found.before, &part);
}

bk_tree_sums bk_reader_locate(const bk_reader *reader, uint32_t sum, uint32_t goal) {
    BK_ASSERT(sum < BK_TREE_SUMS);
    BK_ASSERT(goal <= bk_reader_end(reader).of[sum]);
    if (goal == 0) return (bk_tree_sums){.of = {0}};
    if (sum == BK_SUM_BYTES) return bk_reader_place(reader, (bk_byte){goal});
    const bk_tree_goal tree_goal = {.sum = sum, .target = goal, .ends_inside = true};
    const bk_tree_found found = bk_tree_find(reader->nodes, reader->root, &tree_goal);
    const uint32_t rest = goal - found.before.of[sum];
    const uint32_t inside = bk_block_locate(&reader->places, &found.item, sum, rest);
    const bk_tree_sums part = bk_block_sums(&reader->places, found.item.slot, inside);
    return bk_tree_sums_add(&found.before, &part);
}

uint64_t bk_reader_copy(const bk_reader *reader, bk_byte place, uint8_t *to, uint64_t to_bytes) {
    const uint32_t byte = place.at;
    BK_ASSERT(to != NULL || to_bytes == 0);
    const uint32_t size_bytes = reader_bytes(reader);
    BK_ASSERT(byte <= size_bytes);
    const uint32_t rest_bytes = size_bytes - byte;
    const uint32_t wanted_bytes = to_bytes < rest_bytes ? (uint32_t)to_bytes : rest_bytes;
    uint32_t copied_bytes = 0;
    while (copied_bytes < wanted_bytes) {
        const bk_chunk chunk = bk_reader_chunk_after(reader, (bk_byte){byte + copied_bytes});
        const uint32_t missing_bytes = wanted_bytes - copied_bytes;
        const uint32_t part_bytes = chunk.size_bytes < missing_bytes ? chunk.size_bytes
                                                                     : missing_bytes;
        BK_ASSERT(part_bytes > 0);
        bk_memory_copy(&to[copied_bytes], chunk.text, part_bytes);
        copied_bytes += part_bytes;
    }
    return copied_bytes;
}

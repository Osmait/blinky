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

blk_tree_sums blk_reader_end(const blk_reader *reader) {
    BLK_ASSERT(reader->nodes != NULL);
    BLK_ASSERT(reader->places.of != NULL);
    return blk_tree_total(reader->nodes, reader->root);
}

blk_chunk blk_reader_chunk_after(const blk_reader *reader, blk_byte place) {
    const uint32_t byte = place.at;
    const uint32_t size_bytes = blk_reader_end(reader).of[BLK_SUM_BYTES];
    BLK_ASSERT(byte <= size_bytes);
    if (byte == size_bytes) return (blk_chunk){.text = NULL, .size_bytes = 0};
    const blk_tree_spot spot = blk_tree_find_spot(reader->nodes, reader->root, byte, false);
    const uint32_t inside = byte - spot.start;
    BLK_ASSERT(inside < spot.size);
    return (blk_chunk){
        .text = blk_block_letters(&reader->places, spot.slot + inside),
        .size_bytes = spot.size - inside,
    };
}

blk_chunk blk_reader_chunk_before(const blk_reader *reader, blk_byte place) {
    const uint32_t byte = place.at;
    BLK_ASSERT(byte <= blk_reader_end(reader).of[BLK_SUM_BYTES]);
    if (byte == 0) return (blk_chunk){.text = NULL, .size_bytes = 0};
    const blk_tree_spot spot = blk_tree_find_spot(reader->nodes, reader->root, byte, true);
    BLK_ASSERT(spot.start < byte);
    BLK_ASSERT(byte - spot.start <= spot.size);
    return (blk_chunk){
        .text = blk_block_letters(&reader->places, spot.slot),
        .size_bytes = byte - spot.start,
    };
}

bool blk_reader_is_place(const blk_reader *reader, uint64_t byte) {
    BLK_ASSERT(reader->nodes != NULL);
    const uint32_t size_bytes = blk_reader_end(reader).of[BLK_SUM_BYTES];
    if (byte > size_bytes) return false;
    if (byte == 0 || byte == size_bytes) return true;
    const blk_tree_spot spot = blk_tree_find_spot(
        reader->nodes, reader->root, (uint32_t)byte, false);
    const uint32_t inside = (uint32_t)byte - spot.start;
    BLK_ASSERT(inside < spot.size);
    return !blk_utf8_is_tail(*blk_block_letters(&reader->places, spot.slot + inside));
}

blk_tree_sums blk_reader_place(const blk_reader *reader, blk_byte place) {
    const uint32_t byte = place.at;
    BLK_ASSERT(byte <= blk_reader_end(reader).of[BLK_SUM_BYTES]);
    if (byte == 0) return (blk_tree_sums){.of = {0}};
    const blk_tree_goal goal = {.sum = BLK_SUM_BYTES, .target = byte, .ends_inside = true};
    const blk_tree_found found = blk_tree_find(reader->nodes, reader->root, &goal);
    const uint32_t inside = byte - found.before.of[BLK_SUM_BYTES];
    BLK_ASSERT(inside > 0);
    if (inside == found.item.sums.of[BLK_SUM_BYTES]) {
        return blk_tree_sums_add(&found.before, &found.item.sums);
    }
    BLK_ASSERT(!blk_utf8_is_tail(*blk_block_letters(&reader->places, found.item.slot + inside)));
    const blk_tree_sums part = blk_block_sums(&reader->places, found.item.slot, inside);
    return blk_tree_sums_add(&found.before, &part);
}

blk_tree_sums blk_reader_locate(const blk_reader *reader, uint32_t sum, uint32_t goal) {
    BLK_ASSERT(sum < BLK_TREE_SUMS);
    BLK_ASSERT(goal <= blk_reader_end(reader).of[sum]);
    if (goal == 0) return (blk_tree_sums){.of = {0}};
    if (sum == BLK_SUM_BYTES) return blk_reader_place(reader, (blk_byte){goal});
    const blk_tree_goal tree_goal = {.sum = sum, .target = goal, .ends_inside = true};
    const blk_tree_found found = blk_tree_find(reader->nodes, reader->root, &tree_goal);
    const uint32_t rest = goal - found.before.of[sum];
    const uint32_t inside = blk_block_locate(&reader->places, &found.item, sum, rest);
    const blk_tree_sums part = blk_block_sums(&reader->places, found.item.slot, inside);
    return blk_tree_sums_add(&found.before, &part);
}

uint64_t blk_reader_copy(const blk_reader *reader, blk_byte place, uint8_t *to, uint64_t to_bytes) {
    const uint32_t byte = place.at;
    BLK_ASSERT(to != NULL || to_bytes == 0);
    const uint32_t size_bytes = blk_reader_end(reader).of[BLK_SUM_BYTES];
    BLK_ASSERT(byte <= size_bytes);
    const uint32_t rest_bytes = size_bytes - byte;
    const uint32_t wanted_bytes = to_bytes < rest_bytes ? (uint32_t)to_bytes : rest_bytes;
    uint32_t copied_bytes = 0;
    while (copied_bytes < wanted_bytes) {
        const blk_chunk chunk = blk_reader_chunk_after(reader, (blk_byte){byte + copied_bytes});
        const uint32_t missing_bytes = wanted_bytes - copied_bytes;
        const uint32_t part_bytes = chunk.size_bytes < missing_bytes ? chunk.size_bytes
                                                                     : missing_bytes;
        BLK_ASSERT(part_bytes > 0);
        blk_memory_copy(&to[copied_bytes], chunk.text, part_bytes);
        copied_bytes += part_bytes;
    }
    return copied_bytes;
}

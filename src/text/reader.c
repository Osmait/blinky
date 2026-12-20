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

ed_tree_sums ed_reader_end(const ed_reader *reader) {
    ED_ASSERT(reader->nodes != NULL);
    ED_ASSERT(reader->places.of != NULL);
    return ed_tree_total(reader->nodes, reader->root);
}

ed_chunk ed_reader_chunk_after(const ed_reader *reader, ed_byte place) {
    const uint32_t byte = place.at;
    const uint32_t size_bytes = ed_reader_end(reader).of[ED_SUM_BYTES];
    ED_ASSERT(byte <= size_bytes);
    if (byte == size_bytes) return (ed_chunk){.text = NULL, .size_bytes = 0};
    const ed_tree_goal goal = {.sum = ED_SUM_BYTES, .target = byte, .ends_inside = false};
    const ed_tree_found found = ed_tree_find(reader->nodes, reader->root, &goal);
    const uint32_t inside = byte - found.before.of[ED_SUM_BYTES];
    ED_ASSERT(inside < found.item.sums.of[ED_SUM_BYTES]);
    return (ed_chunk){
        .text = ed_block_letters(&reader->places, found.item.slot + inside),
        .size_bytes = found.item.sums.of[ED_SUM_BYTES] - inside,
    };
}

ed_chunk ed_reader_chunk_before(const ed_reader *reader, ed_byte place) {
    const uint32_t byte = place.at;
    ED_ASSERT(byte <= ed_reader_end(reader).of[ED_SUM_BYTES]);
    if (byte == 0) return (ed_chunk){.text = NULL, .size_bytes = 0};
    const ed_tree_goal goal = {.sum = ED_SUM_BYTES, .target = byte, .ends_inside = true};
    const ed_tree_found found = ed_tree_find(reader->nodes, reader->root, &goal);
    ED_ASSERT(found.before.of[ED_SUM_BYTES] < byte);
    return (ed_chunk){
        .text = ed_block_letters(&reader->places, found.item.slot),
        .size_bytes = byte - found.before.of[ED_SUM_BYTES],
    };
}

bool ed_reader_is_place(const ed_reader *reader, uint64_t byte) {
    ED_ASSERT(reader->nodes != NULL);
    const uint32_t size_bytes = ed_reader_end(reader).of[ED_SUM_BYTES];
    if (byte > size_bytes) return false;
    if (byte == 0 || byte == size_bytes) return true;
    const ed_chunk chunk = ed_reader_chunk_after(reader, (ed_byte){(uint32_t)byte});
    ED_ASSERT(chunk.size_bytes > 0);
    return !ed_utf8_is_tail(chunk.text[0]);
}

ed_tree_sums ed_reader_place(const ed_reader *reader, ed_byte place) {
    const uint32_t byte = place.at;
    ED_ASSERT(byte <= ed_reader_end(reader).of[ED_SUM_BYTES]);
    if (byte == 0) return (ed_tree_sums){.of = {0}};
    const ed_tree_goal goal = {.sum = ED_SUM_BYTES, .target = byte, .ends_inside = true};
    const ed_tree_found found = ed_tree_find(reader->nodes, reader->root, &goal);
    const uint32_t inside = byte - found.before.of[ED_SUM_BYTES];
    ED_ASSERT(inside > 0);
    if (inside == found.item.sums.of[ED_SUM_BYTES]) {
        return ed_tree_sums_add(&found.before, &found.item.sums);
    }
    ED_ASSERT(!ed_utf8_is_tail(*ed_block_letters(&reader->places, found.item.slot + inside)));
    const ed_tree_sums part = ed_block_sums(&reader->places, found.item.slot, inside);
    return ed_tree_sums_add(&found.before, &part);
}

ed_tree_sums ed_reader_locate(const ed_reader *reader, uint32_t sum, uint32_t goal) {
    ED_ASSERT(sum < ED_TREE_SUMS);
    ED_ASSERT(goal <= ed_reader_end(reader).of[sum]);
    if (goal == 0) return (ed_tree_sums){.of = {0}};
    if (sum == ED_SUM_BYTES) return ed_reader_place(reader, (ed_byte){goal});
    const ed_tree_goal tree_goal = {.sum = sum, .target = goal, .ends_inside = true};
    const ed_tree_found found = ed_tree_find(reader->nodes, reader->root, &tree_goal);
    const uint32_t rest = goal - found.before.of[sum];
    const uint32_t inside = ed_block_locate(&reader->places, &found.item, sum, rest);
    const ed_tree_sums part = ed_block_sums(&reader->places, found.item.slot, inside);
    return ed_tree_sums_add(&found.before, &part);
}

uint64_t ed_reader_copy(const ed_reader *reader, ed_byte place, uint8_t *to, uint64_t to_bytes) {
    const uint32_t byte = place.at;
    ED_ASSERT(to != NULL || to_bytes == 0);
    const uint32_t size_bytes = ed_reader_end(reader).of[ED_SUM_BYTES];
    ED_ASSERT(byte <= size_bytes);
    const uint32_t rest_bytes = size_bytes - byte;
    const uint32_t wanted_bytes = to_bytes < rest_bytes ? (uint32_t)to_bytes : rest_bytes;
    uint32_t copied_bytes = 0;
    while (copied_bytes < wanted_bytes) {
        const ed_chunk chunk = ed_reader_chunk_after(reader, (ed_byte){byte + copied_bytes});
        const uint32_t missing_bytes = wanted_bytes - copied_bytes;
        const uint32_t part_bytes = chunk.size_bytes < missing_bytes ? chunk.size_bytes
                                                                     : missing_bytes;
        ED_ASSERT(part_bytes > 0);
        ed_memory_copy(&to[copied_bytes], chunk.text, part_bytes);
        copied_bytes += part_bytes;
    }
    return copied_bytes;
}

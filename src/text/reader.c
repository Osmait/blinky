#include "text/reader.h"

#include "base/assert.h"
#include "base/memory.h"
#include "base/tree.h"
#include "base/tree_nodes.h"
#include "base/units.h"
#include "base/utf8.h"
#include "text/blocks.h"

#include <stdbool.h>
#include <stddef.h>
#include <stdint.h>

bk_tree_sums bk_reader_end(const bk_reader *reader) {
    BK_ASSERT(reader->nodes != NULL);
    BK_ASSERT(reader->places.of != NULL);
    return bk_tree_total(reader->nodes, reader->root);
}

uint32_t bk_reader_sum(const bk_reader *reader, uint32_t sum) {
    BK_ASSERT(reader->nodes != NULL);
    BK_ASSERT(sum < BK_TREE_SUMS);
    if (reader->root == BK_TREE_NONE) return 0;
    return bk_tree_node_sum(bk_tree_node_at(reader->nodes, reader->root), sum);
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

bk_chunk bk_reader_chunk_near(const bk_reader *reader, bk_byte place, bk_reader_near *near) {
    BK_ASSERT(near != NULL);
    BK_ASSERT(near->chunk.text != NULL || near->chunk.size_bytes == 0);
    // Before its start the number goes around, and is larger than any piece.
    const uint32_t inside = place.at - near->start;
    if (inside < near->chunk.size_bytes) {
        return (bk_chunk){
            .text = &near->chunk.text[inside], .size_bytes = near->chunk.size_bytes - inside};
    }
    const bool is_next = inside == near->chunk.size_bytes && near->leaf != NULL &&
                         near->at + 1U < near->leaf->count;
    if (is_next) {
        near->at += 1;
        near->chunk = (bk_chunk){
            .text = bk_block_letters(&reader->places, near->leaf->slots[near->at]),
            .size_bytes = near->leaf->sums[BK_SUM_BYTES][near->at]};
        near->start = place.at;
        return near->chunk;
    }
    if (place.at == reader_bytes(reader)) {
        *near = (bk_reader_near){.start = place.at};
        return near->chunk;
    }
    const bk_tree_spot spot = bk_tree_find_spot(reader->nodes, reader->root, place.at, false);
    BK_ASSERT(place.at - spot.start < spot.size);
    *near = (bk_reader_near){.leaf = spot.leaf, .start = place.at, .at = spot.at};
    near->chunk = (bk_chunk){
        .text = bk_block_letters(&reader->places, spot.slot + (place.at - spot.start)),
        .size_bytes = spot.size - (place.at - spot.start)};
    return near->chunk;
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

bool bk_reader_is_place_near(const bk_reader *reader, uint64_t byte, bk_reader_near *near) {
    BK_ASSERT(near != NULL);
    if (byte > reader_bytes(reader)) return false;
    const bk_chunk chunk = bk_reader_chunk_near(reader, (bk_byte){(uint32_t)byte}, near);
    BK_ASSERT(chunk.size_bytes > 0 || byte == reader_bytes(reader));
    return chunk.size_bytes == 0 || !bk_utf8_is_tail(chunk.text[0]);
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

// Farther than this, going down the tree costs less than counting.
#define COUNTED_BYTES 256U

bk_tree_sums bk_reader_place_from(
    const bk_reader *reader, bk_byte place, const bk_tree_sums *known) {
    const uint32_t from = known->of[BK_SUM_BYTES];
    const bool is_after = place.at > from;
    const uint32_t start = is_after ? from : place.at;
    const uint32_t end = is_after ? place.at : from;
    BK_ASSERT(end <= reader_bytes(reader));
    if (end - start > COUNTED_BYTES) return bk_reader_place(reader, place);
    bk_reader_near near = {.start = 0};
    bk_tree_sums between = {.of = {0}};
    uint32_t at = start;
    while (at < end) {
        const bk_chunk chunk = bk_reader_chunk_near(reader, (bk_byte){at}, &near);
        const uint32_t left = end - at;
        const uint32_t size = chunk.size_bytes < left ? chunk.size_bytes : left;
        BK_ASSERT(size > 0);
        BK_ASSERT(!bk_utf8_is_tail(chunk.text[0]));
        BK_ASSERT(size == chunk.size_bytes || !bk_utf8_is_tail(chunk.text[size]));
        const bk_utf8_counts counts = bk_utf8_count(chunk.text, size);
        const bk_tree_sums part = {.of = {size, counts.breaks, counts.points, counts.units}};
        between = bk_tree_sums_add(&between, &part);
        at += size;
    }
    return is_after ? bk_tree_sums_add(known, &between) : bk_tree_sums_subtract(known, &between);
}

bk_tree_sums bk_reader_locate(const bk_reader *reader, uint32_t sum, uint32_t goal) {
    BK_ASSERT(sum < BK_TREE_SUMS);
    BK_ASSERT(goal <= bk_reader_sum(reader, sum));
    if (goal == 0) return (bk_tree_sums){.of = {0}};
    if (sum == BK_SUM_BYTES) return bk_reader_place(reader, (bk_byte){goal});
    const bk_tree_goal tree_goal = {.sum = sum, .target = goal, .ends_inside = true};
    const bk_tree_found found = bk_tree_find(reader->nodes, reader->root, &tree_goal);
    const uint32_t rest = goal - found.before.of[sum];
    const uint32_t inside = bk_block_locate(&reader->places, &found.item, sum, rest);
    const bk_tree_sums part = bk_block_sums(&reader->places, found.item.slot, inside);
    return bk_tree_sums_add(&found.before, &part);
}

// Most lines end close to where they start, and then the tree is not needed again.
#define LINE_LOOKED_BYTES 512U
#define LINE_LOOKED_PIECES 4U

// Of a line that starts there. `near` ends where the line does, if that is close.
static bk_line_bytes line_from(
    const bk_reader *reader, bk_line line, uint32_t start, bk_reader_near *near) {
    uint32_t looked = 0;
    for (uint32_t piece = 0; piece < LINE_LOOKED_PIECES && looked < LINE_LOOKED_BYTES; piece += 1) {
        const bk_chunk chunk = bk_reader_chunk_near(reader, (bk_byte){start + looked}, near);
        if (chunk.size_bytes == 0) break;
        const uint32_t left = LINE_LOOKED_BYTES - looked;
        const uint32_t size = chunk.size_bytes < left ? chunk.size_bytes : left;
        const uint32_t bytes = (uint32_t)bk_utf8_find_byte(chunk.text, size, '\n');
        if (bytes < size) return (bk_line_bytes){.start = start, .end = start + looked + bytes};
        looked += size;
    }
    if (line.at == bk_reader_sum(reader, BK_SUM_BREAKS)) {
        return (bk_line_bytes){.start = start, .end = reader_bytes(reader)};
    }
    BK_ASSERT(looked > 0);
    const uint32_t next = bk_reader_locate(reader, BK_SUM_BREAKS, line.at + 1U).of[BK_SUM_BYTES];
    BK_ASSERT(next > start);
    return (bk_line_bytes){.start = start, .end = next - 1U};
}

bk_line_bytes bk_reader_line_next(const bk_reader *reader, bk_line line, bk_line_bytes before) {
    BK_ASSERT(line.at > 0);
    BK_ASSERT(before.start <= before.end);
    BK_ASSERT(before.end < reader_bytes(reader));
    bk_reader_near near = {.start = 0};
    return line_from(reader, line, before.end + 1U, &near);
}

// The same for any line. `near` starts where the line does.
static uint32_t line_search(const bk_reader *reader, bk_line line, bk_reader_near *near) {
    BK_ASSERT(line.at <= bk_reader_sum(reader, BK_SUM_BREAKS));
    *near = (bk_reader_near){.start = 0};
    if (line.at == 0) return 0;
    const bk_tree_goal goal = {.sum = BK_SUM_BREAKS, .target = line.at, .ends_inside = true};
    const bk_tree_found found = bk_tree_find(reader->nodes, reader->root, &goal);
    const uint32_t breaks = line.at - found.before.of[BK_SUM_BREAKS];
    const uint32_t inside = bk_block_locate(&reader->places, &found.item, BK_SUM_BREAKS, breaks);
    const uint32_t start = found.before.of[BK_SUM_BYTES] + inside;
    const uint32_t bytes = found.item.sums.of[BK_SUM_BYTES] - inside;
    BK_ASSERT(start <= reader_bytes(reader));
    if (bytes == 0) return start;
    near->chunk = (bk_chunk){
        .text = bk_block_letters(&reader->places, found.item.slot + inside), .size_bytes = bytes};
    near->start = start;
    return start;
}

bk_line_bytes bk_reader_line(const bk_reader *reader, bk_line line) {
    bk_reader_near near;
    const uint32_t start = line_search(reader, line, &near);
    BK_ASSERT(near.start == start || near.chunk.text == NULL);
    BK_ASSERT(line.at > 0 || start == 0);
    return line_from(reader, line, start, &near);
}

bk_line_bytes bk_reader_line_seen(const bk_reader *reader, bk_line line, bk_reader_seen *seen) {
    BK_ASSERT(seen != NULL);
    if (seen->has_line && seen->line == line.at) return seen->bytes;
    uint32_t start = 0;
    if (seen->has_line && seen->line + 1U == line.at) {
        BK_ASSERT(seen->bytes.end < reader_bytes(reader));
        start = seen->bytes.end + 1U;
        seen->near = seen->ahead;
        (void)bk_reader_chunk_near(reader, (bk_byte){start}, &seen->near);
    } else {
        start = line_search(reader, line, &seen->near);
    }
    seen->ahead = seen->near;
    seen->bytes = line_from(reader, line, start, &seen->ahead);
    BK_ASSERT(seen->bytes.start == start);
    seen->line = line.at;
    seen->has_line = true;
    return seen->bytes;
}

uint64_t bk_reader_copy(const bk_reader *reader, bk_byte place, uint8_t *to, uint64_t to_bytes) {
    BK_ASSERT(reader->nodes != NULL);
    BK_ASSERT(place.at <= reader_bytes(reader));
    bk_reader_near near = {.start = 0};
    return bk_reader_copy_near(reader, place, to, to_bytes, &near);
}

uint64_t bk_reader_copy_near(
    const bk_reader *reader, bk_byte place, uint8_t *to, uint64_t to_bytes, bk_reader_near *near) {
    const uint32_t byte = place.at;
    BK_ASSERT(to != NULL || to_bytes == 0);
    const uint32_t size_bytes = reader_bytes(reader);
    BK_ASSERT(byte <= size_bytes);
    const uint32_t rest_bytes = size_bytes - byte;
    const uint32_t wanted_bytes = to_bytes < rest_bytes ? (uint32_t)to_bytes : rest_bytes;
    uint32_t copied_bytes = 0;
    while (copied_bytes < wanted_bytes) {
        const bk_chunk chunk = bk_reader_chunk_near(reader, (bk_byte){byte + copied_bytes}, near);
        const uint32_t missing_bytes = wanted_bytes - copied_bytes;
        const uint32_t part_bytes = chunk.size_bytes < missing_bytes ? chunk.size_bytes
                                                                     : missing_bytes;
        BK_ASSERT(part_bytes > 0);
        bk_memory_copy(&to[copied_bytes], chunk.text, part_bytes);
        copied_bytes += part_bytes;
    }
    return copied_bytes;
}

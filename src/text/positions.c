#include "text/positions.h"

#include "base/assert.h"
#include "base/tree.h"
#include "base/tree_nodes.h"
#include "base/units.h"
#include "base/utf8.h"
#include "text/blocks.h"
#include "text/reader.h"

#include <stdbool.h>
#include <stddef.h>
#include <stdint.h>

static uint32_t encoding_sum(blk_encoding encoding) {
    BLK_ASSERT(encoding >= BLK_ENCODING_UTF8);
    BLK_ASSERT(encoding <= BLK_ENCODING_UTF32);
    if (encoding == BLK_ENCODING_UTF8) return BLK_SUM_BYTES;
    return encoding == BLK_ENCODING_UTF16 ? BLK_SUM_UNITS : BLK_SUM_POINTS;
}

uint32_t blk_line_count(const blk_reader *reader) {
    const blk_tree_sums end = blk_reader_end(reader);
    BLK_ASSERT(end.of[BLK_SUM_BREAKS] <= end.of[BLK_SUM_BYTES]);
    BLK_ASSERT(end.of[BLK_SUM_BREAKS] < UINT32_MAX);
    return end.of[BLK_SUM_BREAKS] + 1U;
}

blk_tree_sums blk_line_start(const blk_reader *reader, blk_line line) {
    BLK_ASSERT(line.at < blk_line_count(reader));
    const blk_tree_sums start = blk_reader_locate(reader, BLK_SUM_BREAKS, line.at);
    BLK_ASSERT(start.of[BLK_SUM_BREAKS] == line.at);
    return start;
}

blk_tree_sums blk_line_end(const blk_reader *reader, blk_line line) {
    const uint32_t count = blk_line_count(reader);
    BLK_ASSERT(line.at < count);
    if (line.at + 1U == count) return blk_reader_end(reader);
    const blk_tree_sums next = blk_reader_locate(reader, BLK_SUM_BREAKS, line.at + 1U);
    // Inside there is only `\n`, which is one of everything.
    const blk_tree_sums line_break = {.of = {1, 1, 1, 1}};
    const blk_tree_sums end = blk_tree_sums_subtract(&next, &line_break);
    BLK_ASSERT(end.of[BLK_SUM_BREAKS] == line.at);
    return end;
}

// The last letter that starts at a byte or before it.
static blk_tree_sums position_find_byte(const blk_reader *reader, uint32_t byte) {
    uint32_t start = byte;
    for (uint32_t step = 1; step < BLK_UTF8_LETTER_BYTES_MAX; step += 1) {
        if (blk_reader_is_place(reader, start)) break;
        BLK_ASSERT(start > 0);
        start -= 1;
    }
    BLK_ASSERT(blk_reader_is_place(reader, start));
    return blk_reader_place(reader, (blk_byte){start});
}

blk_tree_sums blk_position_find(
    const blk_reader *reader, blk_position position, blk_encoding encoding) {
    const uint32_t sum = encoding_sum(encoding);
    if (position.line.at >= blk_line_count(reader)) return blk_reader_end(reader);
    const uint32_t start = blk_line_start(reader, position.line).of[sum];
    const uint32_t end = blk_line_end(reader, position.line).of[sum];
    BLK_ASSERT(start <= end);
    if (position.column >= end - start) return blk_line_end(reader, position.line);
    const uint32_t goal = start + position.column;
    BLK_ASSERT(goal < end);
    if (sum == BLK_SUM_BYTES) return position_find_byte(reader, goal);
    return blk_reader_locate(reader, sum, goal);
}

static bool position_is_before(const blk_position *left, const blk_position *right) {
    if (left->line.at != right->line.at) return left->line.at < right->line.at;
    return left->column < right->column;
}

blk_places blk_range_find(const blk_reader *reader, const blk_range *range, blk_encoding encoding) {
    BLK_ASSERT(range != NULL);
    const bool is_turned = position_is_before(&range->end, &range->start);
    const blk_position first = is_turned ? range->end : range->start;
    const blk_position last = is_turned ? range->start : range->end;
    const blk_tree_sums start = blk_position_find(reader, first, encoding);
    blk_places places = {.start = start, .end = start};
    if (!position_is_before(&first, &last)) return places;
    places.end = blk_position_find(reader, last, encoding);
    BLK_ASSERT(places.start.of[BLK_SUM_BYTES] <= places.end.of[BLK_SUM_BYTES]);
    if (last.line.at >= blk_line_count(reader)) return places;
    if (blk_position_of(reader, &places.end, encoding).column == last.column) return places;
    // It is inside of a letter, or after the end of the line.
    const blk_byte cut = {places.end.of[BLK_SUM_BYTES]};
    if (cut.at == blk_line_end(reader, last.line).of[BLK_SUM_BYTES]) return places;
    const blk_chunk chunk = blk_reader_chunk_after(reader, cut);
    const uint32_t letter_bytes = blk_utf8_letter_bytes(chunk.text, chunk.size_bytes);
    BLK_ASSERT(letter_bytes > 1);
    places.end = blk_reader_place(reader, (blk_byte){cut.at + letter_bytes});
    BLK_ASSERT(places.end.of[BLK_SUM_BREAKS] == last.line.at);
    return places;
}

blk_position blk_position_of(
    const blk_reader *reader, const blk_tree_sums *place, blk_encoding encoding) {
    const uint32_t sum = encoding_sum(encoding);
    const blk_line line = {place->of[BLK_SUM_BREAKS]};
    const blk_tree_sums start = blk_line_start(reader, line);
    BLK_ASSERT(start.of[BLK_SUM_BYTES] <= place->of[BLK_SUM_BYTES]);
    BLK_ASSERT(start.of[sum] <= place->of[sum]);
    return (blk_position){.line = line, .column = place->of[sum] - start.of[sum]};
}

blk_tree_sums blk_unit_find(const blk_reader *reader, blk_unit unit) {
    const uint32_t end = blk_reader_end(reader).of[BLK_SUM_UNITS];
    const uint32_t goal = unit.at < end ? unit.at : end;
    const blk_tree_sums place = blk_reader_locate(reader, BLK_SUM_UNITS, goal);
    BLK_ASSERT(place.of[BLK_SUM_UNITS] <= goal);
    BLK_ASSERT(goal - place.of[BLK_SUM_UNITS] < 2); // Inside a pair, at most.
    return place;
}

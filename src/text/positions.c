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

static uint32_t encoding_sum(bk_encoding encoding) {
    BK_ASSERT(encoding >= BK_ENCODING_UTF8);
    BK_ASSERT(encoding <= BK_ENCODING_UTF32);
    if (encoding == BK_ENCODING_UTF8) return BK_SUM_BYTES;
    return encoding == BK_ENCODING_UTF16 ? BK_SUM_UNITS : BK_SUM_POINTS;
}

uint32_t bk_line_count(const bk_reader *reader) {
    BK_ASSERT(reader != NULL);
    const uint32_t breaks = bk_reader_sum(reader, BK_SUM_BREAKS);
    BK_ASSERT(breaks < UINT32_MAX);
    return breaks + 1U;
}

bk_tree_sums bk_line_start(const bk_reader *reader, bk_line line) {
    BK_ASSERT(line.at < bk_line_count(reader));
    const bk_tree_sums start = bk_reader_locate(reader, BK_SUM_BREAKS, line.at);
    BK_ASSERT(start.of[BK_SUM_BREAKS] == line.at);
    return start;
}

bk_tree_sums bk_line_end(const bk_reader *reader, bk_line line) {
    const uint32_t count = bk_line_count(reader);
    BK_ASSERT(line.at < count);
    if (line.at + 1U == count) return bk_reader_end(reader);
    const bk_tree_sums next = bk_reader_locate(reader, BK_SUM_BREAKS, line.at + 1U);
    // Inside there is only `\n`, which is one of everything.
    const bk_tree_sums line_break = {.of = {1, 1, 1, 1}};
    const bk_tree_sums end = bk_tree_sums_subtract(&next, &line_break);
    BK_ASSERT(end.of[BK_SUM_BREAKS] == line.at);
    return end;
}

// The last letter that starts at a byte or before it.
static bk_tree_sums position_find_byte(const bk_reader *reader, uint32_t byte) {
    uint32_t start = byte;
    for (uint32_t step = 1; step < BK_UTF8_LETTER_BYTES_MAX; step += 1) {
        if (bk_reader_is_place(reader, start)) break;
        BK_ASSERT(start > 0);
        start -= 1;
    }
    BK_ASSERT(bk_reader_is_place(reader, start));
    return bk_reader_place(reader, (bk_byte){start});
}

bk_tree_sums bk_position_find(const bk_reader *reader, bk_position position, bk_encoding encoding) {
    const uint32_t sum = encoding_sum(encoding);
    if (position.line.at >= bk_line_count(reader)) return bk_reader_end(reader);
    const uint32_t start = bk_line_start(reader, position.line).of[sum];
    bk_tree_sums place = bk_line_end(reader, position.line);
    BK_ASSERT(start <= place.of[sum]);
    if (position.column < place.of[sum] - start) {
        const uint32_t goal = start + position.column;
        place = sum == BK_SUM_BYTES ? position_find_byte(reader, goal)
                                    : bk_reader_locate(reader, sum, goal);
    }
    BK_ASSERT(place.of[BK_SUM_BREAKS] == position.line.at);
    return place;
}

static bool position_is_before(const bk_position *left, const bk_position *right) {
    if (left->line.at != right->line.at) return left->line.at < right->line.at;
    return left->column < right->column;
}

bk_places bk_range_find(const bk_reader *reader, const bk_range *range, bk_encoding encoding) {
    BK_ASSERT(range != NULL);
    const bool is_turned = position_is_before(&range->end, &range->start);
    const bk_position first = is_turned ? range->end : range->start;
    const bk_position last = is_turned ? range->start : range->end;
    const bk_tree_sums start = bk_position_find(reader, first, encoding);
    bk_places places = {.start = start, .end = start};
    if (!position_is_before(&first, &last)) return places;
    places.end = bk_position_find(reader, last, encoding);
    BK_ASSERT(places.start.of[BK_SUM_BYTES] <= places.end.of[BK_SUM_BYTES]);
    if (last.line.at >= bk_line_count(reader)) return places;
    if (bk_position_of(reader, &places.end, encoding).column == last.column) return places;
    // It is inside of a letter, or after the end of the line.
    const bk_byte cut = {places.end.of[BK_SUM_BYTES]};
    if (cut.at == bk_line_end(reader, last.line).of[BK_SUM_BYTES]) return places;
    const bk_chunk chunk = bk_reader_chunk_after(reader, cut);
    const uint32_t letter_bytes = bk_utf8_letter_bytes(chunk.text, chunk.size_bytes);
    BK_ASSERT(letter_bytes > 1);
    places.end = bk_reader_place(reader, (bk_byte){cut.at + letter_bytes});
    BK_ASSERT(places.end.of[BK_SUM_BREAKS] == last.line.at);
    return places;
}

bk_position bk_position_of(
    const bk_reader *reader, const bk_tree_sums *place, bk_encoding encoding) {
    const uint32_t sum = encoding_sum(encoding);
    const bk_line line = {place->of[BK_SUM_BREAKS]};
    const bk_tree_sums start = bk_line_start(reader, line);
    BK_ASSERT(start.of[BK_SUM_BYTES] <= place->of[BK_SUM_BYTES]);
    BK_ASSERT(start.of[sum] <= place->of[sum]);
    return (bk_position){.line = line, .column = place->of[sum] - start.of[sum]};
}

bk_tree_sums bk_unit_find(const bk_reader *reader, bk_unit unit) {
    const uint32_t end = bk_reader_end(reader).of[BK_SUM_UNITS];
    const uint32_t goal = unit.at < end ? unit.at : end;
    const bk_tree_sums place = bk_reader_locate(reader, BK_SUM_UNITS, goal);
    BK_ASSERT(place.of[BK_SUM_UNITS] <= goal);
    BK_ASSERT(goal - place.of[BK_SUM_UNITS] < 2); // Inside a pair, at most.
    return place;
}

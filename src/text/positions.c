#include "text/positions.h"

#include "base/assert.h"
#include "base/tree.h"
#include "base/tree_nodes.h"
#include "base/units.h"
#include "base/utf8.h"
#include "text/blocks.h"
#include "text/reader.h"

#include <stdint.h>

static uint32_t encoding_sum(ed_encoding encoding) {
    ED_ASSERT(encoding >= ED_ENCODING_UTF8);
    ED_ASSERT(encoding <= ED_ENCODING_UTF32);
    if (encoding == ED_ENCODING_UTF8) return ED_SUM_BYTES;
    return encoding == ED_ENCODING_UTF16 ? ED_SUM_UNITS : ED_SUM_POINTS;
}

uint32_t ed_line_count(const ed_reader *reader) {
    const ed_tree_sums end = ed_reader_end(reader);
    ED_ASSERT(end.of[ED_SUM_BREAKS] <= end.of[ED_SUM_BYTES]);
    ED_ASSERT(end.of[ED_SUM_BREAKS] < UINT32_MAX);
    return end.of[ED_SUM_BREAKS] + 1U;
}

ed_tree_sums ed_line_start(const ed_reader *reader, ed_line line) {
    ED_ASSERT(line.at < ed_line_count(reader));
    const ed_tree_sums start = ed_reader_locate(reader, ED_SUM_BREAKS, line.at);
    ED_ASSERT(start.of[ED_SUM_BREAKS] == line.at);
    return start;
}

ed_tree_sums ed_line_end(const ed_reader *reader, ed_line line) {
    const uint32_t count = ed_line_count(reader);
    ED_ASSERT(line.at < count);
    if (line.at + 1U == count) return ed_reader_end(reader);
    const ed_tree_sums next = ed_reader_locate(reader, ED_SUM_BREAKS, line.at + 1U);
    // Inside there is only `\n`, which is one of everything.
    const ed_tree_sums line_break = {.of = {1, 1, 1, 1}};
    const ed_tree_sums end = ed_tree_sums_subtract(&next, &line_break);
    ED_ASSERT(end.of[ED_SUM_BREAKS] == line.at);
    return end;
}

// The last letter that starts at a byte or before it.
static ed_tree_sums position_find_byte(const ed_reader *reader, uint32_t byte) {
    uint32_t start = byte;
    for (uint32_t step = 1; step < ED_UTF8_LETTER_BYTES_MAX; step += 1) {
        if (ed_reader_is_place(reader, start)) break;
        ED_ASSERT(start > 0);
        start -= 1;
    }
    ED_ASSERT(ed_reader_is_place(reader, start));
    return ed_reader_place(reader, (ed_byte){start});
}

ed_tree_sums ed_position_find(const ed_reader *reader, ed_position position, ed_encoding encoding) {
    const uint32_t sum = encoding_sum(encoding);
    if (position.line.at >= ed_line_count(reader)) return ed_reader_end(reader);
    const uint32_t start = ed_line_start(reader, position.line).of[sum];
    const uint32_t end = ed_line_end(reader, position.line).of[sum];
    ED_ASSERT(start <= end);
    if (position.column >= end - start) return ed_line_end(reader, position.line);
    const uint32_t goal = start + position.column;
    ED_ASSERT(goal < end);
    if (sum == ED_SUM_BYTES) return position_find_byte(reader, goal);
    return ed_reader_locate(reader, sum, goal);
}

ed_position ed_position_of(
    const ed_reader *reader, const ed_tree_sums *place, ed_encoding encoding) {
    const uint32_t sum = encoding_sum(encoding);
    const ed_line line = {place->of[ED_SUM_BREAKS]};
    const ed_tree_sums start = ed_line_start(reader, line);
    ED_ASSERT(start.of[ED_SUM_BYTES] <= place->of[ED_SUM_BYTES]);
    ED_ASSERT(start.of[sum] <= place->of[sum]);
    return (ed_position){.line = line, .column = place->of[sum] - start.of[sum]};
}

ed_tree_sums ed_unit_find(const ed_reader *reader, ed_unit unit) {
    const uint32_t end = ed_reader_end(reader).of[ED_SUM_UNITS];
    const uint32_t goal = unit.at < end ? unit.at : end;
    const ed_tree_sums place = ed_reader_locate(reader, ED_SUM_UNITS, goal);
    ED_ASSERT(place.of[ED_SUM_UNITS] <= goal);
    ED_ASSERT(goal - place.of[ED_SUM_UNITS] < 2); // Inside a pair, at most.
    return place;
}

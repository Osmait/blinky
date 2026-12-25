#include "language/grow_ranges.h"

#include "base/assert.h"
#include "base/tree_nodes.h"
#include "base/units.h"
#include "edit/cursor.h"
#include "edit/moves.h"
#include "language/bracket_find.h"
#include "rules/language.h"
#include "text/blocks.h"
#include "text/reader.h"

#include <stdbool.h>
#include <stddef.h>
#include <stdint.h>

typedef struct grow_list {
    bk_grow_range *of;
    uint32_t count;
    uint32_t max;
} grow_list;

static void range_add(grow_list *list, uint32_t start, uint32_t end) {
    BK_ASSERT(start <= end);
    BK_ASSERT(list->count <= list->max);
    if (list->count == list->max) return;
    list->of[list->count] = (bk_grow_range){.start = start, .end = end};
    list->count += 1;
}

static uint32_t grow_line_start(const bk_moves *moves, uint32_t line) {
    BK_ASSERT(moves->reader != NULL);
    BK_ASSERT(line < UINT32_MAX);
    return bk_reader_line(moves->reader, (bk_line){line}).start;
}

static uint32_t grow_line_of(const bk_moves *moves, uint32_t byte) {
    BK_ASSERT(moves->reader != NULL);
    BK_ASSERT(bk_reader_is_place(moves->reader, byte));
    return bk_reader_place(moves->reader, (bk_byte){byte}).of[BK_SUM_BREAKS];
}

// `_addBracketLeading`: a pair of several lines, with the text before it, or with the line above
// if the pair starts below it, as a block after its `if`.
static void lead_add(grow_list *list, const bk_moves *moves, uint32_t start, uint32_t end) {
    const uint32_t line = grow_line_of(moves, start);
    BK_ASSERT(start < end);
    if (line == grow_line_of(moves, end)) return;
    const uint32_t from = grow_line_start(moves, line);
    BK_ASSERT(from <= start);
    const uint32_t text = bk_moves_first_text(moves, (bk_line){line});
    if (text != UINT32_MAX && text != start - from) {
        range_add(list, from + text, end);
        range_add(list, from, end);
    }
    if (line == 0) return;
    const uint32_t above = bk_moves_first_text(moves, (bk_line){line - 1U});
    const bk_spot open = {.line = {line}, .column = start - from};
    // Monaco compares columns, which are units.
    if (above == UINT32_MAX || above != bk_moves_units(moves, open)) return;
    const uint32_t above_start = grow_line_start(moves, line - 1U);
    range_add(list, above_start + above, end);
    range_add(list, above_start, end);
}

static void brackets_add(grow_list *list, const bk_grow_place *place, uint32_t byte) {
    BK_ASSERT(place->pairs != NULL);
    uint32_t at = byte;
    bk_bracket_pair pair;
    while (list->count < list->max && bk_bracket_find_enclosing(place->pairs, at, &pair)) {
        BK_ASSERT(pair.is_closed);
        BK_ASSERT(pair.open.end <= pair.close.start);
        range_add(list, pair.open.end, pair.close.start);
        range_add(list, pair.open.start, pair.close.end);
        lead_add(list, place->moves, pair.open.start, pair.close.end);
        // Out of this one, and inside of the next one.
        at = pair.open.start;
    }
}

static bool is_small(uint8_t byte) {
    return byte >= 'a' && byte <= 'z';
}

static bool is_capital(uint8_t byte) {
    return byte >= 'A' && byte <= 'Z';
}

static uint8_t grow_byte_at(const bk_moves *moves, uint32_t at) {
    uint8_t byte = 0;
    BK_ASSERT(moves->reader != NULL);
    const uint64_t copied = bk_reader_copy(moves->reader, (bk_byte){at}, &byte, 1);
    BK_ASSERT(copied <= 1U);
    return byte;
}

// The part of a word that has a place, as `foo` in `fooBar` or in `foo_bar`. All of it is of
// ASCII, so the bytes say it.
static void subword_add(grow_list *list, const bk_moves *moves, bk_grow_range word, uint32_t at) {
    BK_ASSERT(word.start <= at);
    BK_ASSERT(at <= word.end);
    uint8_t last = 0;
    uint32_t start = at + 1U;
    while (start > word.start) {
        const uint8_t byte = start - 1U < word.end ? grow_byte_at(moves, start - 1U) : 0;
        if (start - 1U != at && (byte == '_' || byte == '-')) break;
        if (is_small(byte) && is_capital(last)) break;
        last = byte;
        start -= 1;
    }
    uint32_t end = at;
    // Going back ended in the first letter, and this goes on from the one before the place.
    last = start < at ? grow_byte_at(moves, at - 1U) : 0;
    for (; end < word.end; end += 1) {
        const uint8_t byte = grow_byte_at(moves, end);
        if (is_capital(byte) && is_small(last)) break;
        if (byte == '_' || byte == '-') break;
        last = byte;
    }
    BK_ASSERT(start >= word.start);
    BK_ASSERT(end <= word.end);
    if (start < end) range_add(list, start, end);
}

static void grow_words_add(grow_list *list, const bk_grow_place *place, uint32_t from) {
    const bk_moves *moves = place->moves;
    BK_ASSERT(place->spot.column <= bk_moves_line_bytes(moves, place->spot.line));
    if (place->word != NULL) {
        const bk_grow_range word = {
            .start = from + place->word->start, .end = from + place->word->end};
        BK_ASSERT(word.start < word.end);
        if (place->options.has_subwords) {
            subword_add(list, moves, word, from + place->spot.column);
        }
        range_add(list, word.start, word.end);
    }
    const uint32_t bytes = bk_moves_line_bytes(moves, place->spot.line);
    if (bytes > 0 && bk_moves_first_text(moves, place->spot.line) == UINT32_MAX) {
        range_add(list, from, from + bytes);
    }
}

static bool range_is_inside(bk_grow_range outside, bk_grow_range inside) {
    BK_ASSERT(outside.start <= outside.end);
    BK_ASSERT(inside.start <= inside.end);
    return outside.start <= inside.start && inside.end <= outside.end;
}

static bool range_is_same(bk_grow_range a, bk_grow_range b) {
    BK_ASSERT(a.start <= a.end);
    BK_ASSERT(b.start <= b.end);
    return a.start == b.start && a.end == b.end;
}

// From the inside out: the last to start goes first, and then the first to end.
static bool range_is_before(bk_grow_range a, bk_grow_range b) {
    BK_ASSERT(a.start <= a.end);
    BK_ASSERT(b.start <= b.end);
    if (a.start != b.start) return a.start > b.start;
    return a.end < b.end;
}

// Leaves only the ones that have all the ones before them.
static uint32_t ranges_order(bk_grow_range *ranges, uint32_t count) {
    BK_ASSERT(count > 0);
    BK_ASSERT(count <= BK_GROW_FOUND_MAX);
    for (uint32_t index = 1; index < count; index += 1) {
        const bk_grow_range range = ranges[index];
        uint32_t at = index;
        for (; at > 0 && range_is_before(range, ranges[at - 1U]); at -= 1) {
            ranges[at] = ranges[at - 1U];
        }
        ranges[at] = range;
    }
    uint32_t kept = 1;
    for (uint32_t index = 1; index < count; index += 1) {
        const bk_grow_range last = ranges[kept - 1U];
        if (!range_is_inside(ranges[index], last) || range_is_same(ranges[index], last)) continue;
        ranges[kept] = ranges[index];
        kept += 1;
    }
    return kept;
}

// Between a range and the next one: all the text of its lines, and then all of the lines.
static void grow_lines_add(
    grow_list *list, const bk_moves *moves, bk_grow_range range, bk_grow_range next) {
    const uint32_t first = grow_line_of(moves, range.start);
    const uint32_t last = grow_line_of(moves, range.end);
    BK_ASSERT(first <= last);
    BK_ASSERT(range_is_inside(next, range));
    if (grow_line_of(moves, next.start) == first && grow_line_of(moves, next.end) == last) return;
    const bk_line_bytes first_line = bk_reader_line(moves->reader, (bk_line){first});
    const bk_line_bytes last_line = bk_reader_line(moves->reader, (bk_line){last});
    const bk_grow_range full = {.start = first_line.start, .end = last_line.end};
    const uint32_t text_start = bk_moves_first_text(moves, (bk_line){first});
    const uint32_t text_end = bk_moves_last_text(moves, (bk_line){last});
    bk_grow_range text = full;
    const bool has_text = text_start != UINT32_MAX && text_end != UINT32_MAX;
    if (has_text) {
        text = (bk_grow_range){
            .start = first_line.start + text_start, .end = last_line.start + text_end};
        const bool is_between = range_is_inside(text, range) && !range_is_same(text, range) &&
                                range_is_inside(next, text) && !range_is_same(next, text);
        if (is_between) range_add(list, text.start, text.end);
    }
    if (has_text && range_is_same(full, text)) return;
    if (!range_is_inside(next, full) || range_is_same(next, full)) return;
    range_add(list, full.start, full.end);
}

bk_grow_ranges bk_grow_ranges_find(const bk_grow_place *place, bk_grow_range *room) {
    const bk_moves *moves = place->moves;
    BK_ASSERT(room != NULL);
    BK_ASSERT(place->given != NULL || place->given_count == 0);
    const uint32_t from = grow_line_start(moves, place->spot.line.at);
    const uint32_t byte = from + place->spot.column;
    // The words and the whole text always have room.
    grow_list found = {.of = room, .max = BK_GROW_FOUND_MAX - 4U};
    for (uint32_t index = 0; index < place->given_count; index += 1) {
        const bk_grow_range range = place->given[index];
        if (range.start <= byte && byte <= range.end) range_add(&found, range.start, range.end);
    }
    if (place->given_count == 0 && place->pairs != NULL) brackets_add(&found, place, byte);
    found.max = BK_GROW_FOUND_MAX;
    grow_words_add(&found, place, from);
    range_add(&found, 0, bk_reader_end(moves->reader).of[BK_SUM_BYTES]);
    found.count = ranges_order(found.of, found.count);
    if (!place->options.has_lines) {
        return (bk_grow_ranges){.of = found.of, .count = found.count};
    }
    grow_list all = {.of = room + BK_GROW_FOUND_MAX, .max = BK_GROW_ROOM - BK_GROW_FOUND_MAX};
    range_add(&all, found.of[0].start, found.of[0].end);
    for (uint32_t index = 1; index < found.count; index += 1) {
        grow_lines_add(&all, moves, found.of[index - 1U], found.of[index]);
        range_add(&all, found.of[index].start, found.of[index].end);
    }
    BK_ASSERT(all.count >= found.count);
    return (bk_grow_ranges){.of = all.of, .count = all.count};
}

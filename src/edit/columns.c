#include "edit/columns.h"

#include "base/assert.h"
#include "base/grapheme.h"
#include "base/units.h"
#include "base/utf8.h"
#include "text/letters.h"
#include "text/positions.h"
#include "text/reader.h"

#include <stdbool.h>
#include <stddef.h>
#include <stdint.h>

bool bk_columns_is_emoji(uint32_t point) {
    BK_ASSERT(point <= 0x10FFFFU);
    const bool is_emoji = (point >= 0x1F1E6U && point <= 0x1F1FFU) || point == 8986U ||
                          point == 8987U || point == 9200U || point == 9203U ||
                          (point >= 9728U && point <= 10175U) || point == 11088U ||
                          point == 11093U || (point >= 127744U && point <= 128591U) ||
                          (point >= 128640U && point <= 128764U) ||
                          (point >= 128992U && point <= 129008U) ||
                          (point >= 129280U && point <= 129535U) ||
                          (point >= 129648U && point <= 129782U);
    if (is_emoji) BK_ASSERT(point >= 8986U);
    return is_emoji;
}

bool bk_columns_is_full_width(uint32_t point) {
    BK_ASSERT(point <= 0x10FFFFU);
    const bool is_full = (point >= 0x2E80U && point <= 0xD7AFU) ||
                         (point >= 0xF900U && point <= 0xFAFFU) ||
                         (point >= 0xFF01U && point <= 0xFF5EU) ||
                         (point >= 0xFFE0U && point <= 0xFFE6U);
    if (is_full) BK_ASSERT(point > 0xFFU);
    return is_full;
}

bool bk_columns_is_wide(uint32_t point) {
    BK_ASSERT(point <= 0x10FFFFU);
    const bool is_east_asian = bk_columns_is_full_width(point);
    const bool is_emoji = bk_columns_is_emoji(point);
    if (is_east_asian) BK_ASSERT(!is_emoji);
    return is_east_asian || is_emoji;
}

uint32_t bk_columns_tab_after(uint32_t visible, uint32_t tab_size) {
    BK_ASSERT(tab_size > 0);
    BK_ASSERT(visible < UINT32_MAX - tab_size);
    return visible + tab_size - (visible % tab_size);
}

uint32_t bk_columns_tab_before(uint32_t visible, uint32_t tab_size) {
    BK_ASSERT(tab_size > 0);
    if (visible == 0) return 0;
    const uint32_t stop = visible - 1U - ((visible - 1U) % tab_size);
    BK_ASSERT(stop < visible);
    return stop;
}

// Where the next grapheme takes the visible column. Its first letter says how wide it is.
static uint32_t columns_next(uint32_t point, uint32_t visible, uint32_t tab_size) {
    BK_ASSERT(tab_size > 0);
    if (point == '\t') return bk_columns_tab_after(visible, tab_size);
    const uint32_t width = bk_columns_is_wide(point) ? 2U : 1U;
    BK_ASSERT(visible < UINT32_MAX - width);
    return visible + width;
}

uint32_t bk_columns_visible_after(
    const uint8_t *text, uint32_t text_bytes, uint32_t visible, uint32_t tab_size) {
    BK_ASSERT(text != NULL || text_bytes == 0);
    BK_ASSERT(tab_size > 0);
    bk_grapheme state = {.has_last = false};
    // The space before the text decides whether its first letter starts a grapheme.
    if (visible > 0) (void)bk_grapheme_next(&state, ' ');
    uint32_t result = visible;
    uint32_t at = 0;
    while (at < text_bytes) {
        const uint32_t bytes = bk_utf8_letter_bytes(&text[at], text_bytes - at);
        const uint32_t point = bytes == 0 ? 0xFFFDU : bk_utf8_point(&text[at]);
        if (bk_grapheme_next(&state, point) || (at == 0 && visible == 0)) {
            result = columns_next(point, result, tab_size);
        }
        at += bytes == 0 ? 1U : bytes;
    }
    BK_ASSERT(result >= visible);
    return result;
}

// The bounds of a line, in bytes of the text.
typedef struct columns_line {
    uint32_t start;
    uint32_t end;
} columns_line;

static columns_line columns_line_of(const bk_reader *reader, bk_line line) {
    BK_ASSERT(line.at < bk_line_count(reader));
    // One search in the tree, and not one for each end.
    const bk_line_bytes bytes = bk_reader_line(reader, line);
    const columns_line bounds = {.start = bytes.start, .end = bytes.end};
    BK_ASSERT(bounds.start <= bounds.end);
    return bounds;
}

// The blanks before a text decide whether its first letter starts a grapheme.
bk_columns_walk bk_columns_walk_start(uint32_t blanks) {
    BK_ASSERT(blanks < UINT32_MAX);
    bk_columns_walk walk = {.visible = blanks};
    if (blanks > 0) (void)bk_grapheme_next(&walk.state, ' ');
    BK_ASSERT(walk.state.has_last == (blanks > 0));
    return walk;
}

static bool columns_is_plain(uint8_t letter) {
    return (letter >= ' ' && letter <= '~') || letter == '\t';
}

// Goes over the letters of ASCII that are next in a piece, which are most of the code. Each one is
// a grapheme, unless the letter before them joins the first one.
static void columns_plain(
    bk_columns_walk *walk, bk_letters *letters, uint32_t end, uint32_t tab_size) {
    const uint8_t last = walk->state.last;
    BK_ASSERT(letters->place.at >= letters->chunk_start);
    BK_ASSERT(letters->place.at <= end);
    if (last != BK_GRAPHEME_OTHER && last != BK_GRAPHEME_CONTROL) return;
    const uint32_t from = letters->place.at - letters->chunk_start;
    const uint32_t left = letters->chunk_bytes - from;
    const uint32_t size = end - letters->place.at < left ? end - letters->place.at : left;
    uint32_t visible = walk->visible;
    uint32_t count = 0;
    for (; count < size; count += 1) {
        const uint8_t letter = letters->chunk[from + count];
        if (!columns_is_plain(letter)) break;
        visible = letter == '\t' ? bk_columns_tab_after(visible, tab_size) : visible + 1U;
    }
    if (count == 0) return;
    walk->state = (bk_grapheme){.has_last = false};
    (void)bk_grapheme_next(&walk->state, letters->chunk[from + count - 1U]);
    walk->visible = visible;
    letters->place.at += count;
}

// A grapheme counts if it starts before the place, as Monaco counts the letters before it.
uint32_t bk_columns_walk_to(
    bk_columns_walk *walk, const bk_letters *letters, uint32_t column, uint32_t tab_size) {
    BK_ASSERT(tab_size > 0);
    BK_ASSERT(walk->bytes <= column);
    BK_ASSERT(walk->bytes <= letters->place.at);
    const uint32_t start = letters->place.at - walk->bytes;
    BK_ASSERT(column <= UINT32_MAX - start);
    const uint32_t end = start + column;
    bk_letters next = *letters;
    while (next.place.at < end) {
        columns_plain(walk, &next, end, tab_size);
        if (next.place.at == end) break;
        const bool is_first = !walk->state.has_last;
        uint32_t point = 0;
        if (!bk_letters_next(&next, &point)) break;
        if (bk_grapheme_next(&walk->state, point) || is_first) {
            walk->visible = columns_next(point, walk->visible, tab_size);
        }
    }
    walk->bytes = next.place.at - start;
    return walk->visible;
}

uint32_t bk_columns_visible_at(
    const bk_letters *start, uint32_t column, uint32_t blanks, uint32_t tab_size) {
    BK_ASSERT(tab_size > 0);
    BK_ASSERT(column <= UINT32_MAX - start->place.at);
    bk_columns_walk walk = bk_columns_walk_start(blanks);
    return bk_columns_walk_to(&walk, start, column, tab_size);
}

uint32_t bk_columns_visible_in(const bk_reader *reader, bk_line_bytes line, uint32_t column,
    uint32_t tab_size, bk_reader_near *near) {
    BK_ASSERT(tab_size > 0);
    BK_ASSERT(line.start <= line.end);
    const uint32_t bytes = line.end - line.start;
    const bk_letters start = bk_letters_open_near(reader, (bk_byte){line.start}, near);
    return bk_columns_visible_at(&start, column < bytes ? column : bytes, 0, tab_size);
}

uint32_t bk_columns_visible(
    const bk_reader *reader, bk_line line, uint32_t column, uint32_t tab_size) {
    BK_ASSERT(tab_size > 0);
    BK_ASSERT(line.at < bk_line_count(reader));
    bk_reader_near near = {.start = 0};
    // One search in the tree, and not one for each end.
    return bk_columns_visible_in(reader, bk_reader_line(reader, line), column, tab_size, &near);
}

uint32_t bk_columns_walk_find(bk_columns_walk *walk, const bk_letters *letters, uint32_t bytes,
    uint32_t visible, uint32_t tab_size) {
    BK_ASSERT(tab_size > 0);
    BK_ASSERT(walk->bytes <= bytes);
    BK_ASSERT(walk->bytes <= letters->place.at);
    const uint32_t start = letters->place.at - walk->bytes;
    BK_ASSERT(bytes <= UINT32_MAX - start);
    if (visible <= walk->visible) return walk->bytes;
    bk_letters next = *letters;
    bk_grapheme state = walk->state;
    uint32_t pending_point = 0;
    bool has_pending = false;
    while (next.place.at - start <= bytes) {
        const uint32_t column = next.place.at - start;
        const bk_grapheme before = state;
        uint32_t point = 0;
        const bool has_point = column < bytes && bk_letters_next(&next, &point);
        const bool is_break = !has_point || bk_grapheme_next(&state, point);
        if (has_pending && is_break) {
            const uint32_t after = columns_next(pending_point, walk->visible, tab_size);
            const bool is_after = after < visible || after - visible < visible - walk->visible;
            if (is_after) *walk = (bk_columns_walk){column, after, before};
            if (after >= visible) return walk->bytes;
            has_pending = false;
        }
        if (!has_point) break;
        if (!has_pending) pending_point = point;
        has_pending = true;
    }
    return bytes;
}

uint32_t bk_columns_find_at(
    const bk_letters *start, uint32_t bytes, uint32_t blanks, uint32_t visible, uint32_t tab_size) {
    BK_ASSERT(tab_size > 0);
    BK_ASSERT(bytes <= UINT32_MAX - start->place.at);
    bk_columns_walk walk = bk_columns_walk_start(blanks);
    return bk_columns_walk_find(&walk, start, bytes, visible, tab_size);
}

uint32_t bk_columns_find(
    const bk_reader *reader, bk_line line, uint32_t visible, uint32_t tab_size) {
    BK_ASSERT(tab_size > 0);
    BK_ASSERT(line.at < bk_line_count(reader));
    const columns_line bounds = columns_line_of(reader, line);
    const bk_letters letters = bk_letters_open(reader, (bk_byte){bounds.start});
    return bk_columns_find_at(&letters, bounds.end - bounds.start, 0, visible, tab_size);
}

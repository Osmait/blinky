#include "text/guess.h"

#include "base/assert.h"
#include "base/units.h"
#include "text/blocks.h"
#include "text/positions.h"
#include "text/reader.h"

#include <stdbool.h>
#include <stddef.h>
#include <stdint.h>

#define GUESS_SIZE_MAX 8U // Of a tab.

// A line with text. Its indentation is only spaces and tabs, so its bytes are its units.
typedef struct guess_line {
    uint32_t start; // In bytes of the text.
    uint32_t indent;
    uint32_t end;
    uint32_t index;
    bk_reader_near near; // A piece of the text, where it starts.
    bool has_tabs;
} guess_line;

// How two lines one after the other differ, as `SpacesDiffResult`.
typedef struct guess_change {
    uint32_t spaces;
    bool is_alignment;
} guess_change;

// Reads some bytes one after another.
typedef struct guess_letters {
    const bk_reader *reader;
    bk_reader_near near;
    bk_chunk chunk;
    uint32_t place; // Of the text, where the chunk starts.
    uint32_t at;    // In the chunk.
} guess_letters;

// `near` is a piece that was read close to there, so most times the tree is not asked.
static guess_letters guess_from(
    const bk_reader *reader, uint32_t place, const bk_reader_near *near) {
    BK_ASSERT(reader != NULL);
    BK_ASSERT(near != NULL);
    guess_letters letters = {.reader = reader, .near = *near, .place = place};
    letters.chunk = bk_reader_chunk_near(reader, (bk_byte){place}, &letters.near);
    return letters;
}

// The next byte. There is one more.
static uint8_t guess_next(guess_letters *letters) {
    if (letters->at == letters->chunk.size_bytes) {
        letters->place += letters->at;
        letters->chunk = bk_reader_chunk_near(
            letters->reader, (bk_byte){letters->place}, &letters->near);
        letters->at = 0;
    }
    BK_ASSERT(letters->chunk.text != NULL);
    BK_ASSERT(letters->at < letters->chunk.size_bytes);
    const uint8_t letter = letters->chunk.text[letters->at];
    letters->at += 1U;
    return letter;
}

// A letter of a line.
static uint8_t guess_letter(const bk_reader *reader, const guess_line *line, uint32_t place) {
    BK_ASSERT(place >= line->start);
    BK_ASSERT(place < line->end);
    guess_letters letters = guess_from(reader, place, &line->near);
    return guess_next(&letters);
}

// Whether a line has something that is not a space nor a tab, and then where.
static bool guess_read(
    const bk_reader *reader, uint32_t index, bk_reader_seen *seen, guess_line *line) {
    const bk_line_bytes bytes = bk_reader_line_seen(reader, (bk_line){index}, seen);
    const uint32_t end = bytes.end;
    BK_ASSERT(bytes.start <= end);
    *line = (guess_line){.start = bytes.start, .end = end, .index = index, .near = seen->near};
    BK_ASSERT(line->indent == 0);
    if (line->start == end) return false;
    guess_letters letters = guess_from(reader, line->start, &line->near);
    for (uint32_t place = line->start; place < end; place += 1) {
        const uint8_t letter = guess_next(&letters);
        if (letter == '\t') {
            line->has_tabs = true;
        } else if (letter != ' ') {
            line->indent = place - line->start;
            return true;
        }
    }
    return false;
}

// The spaces and the tabs of an indentation after what it shares with another one.
typedef struct guess_rest {
    uint32_t spaces;
    uint32_t tabs;
} guess_rest;

static guess_rest guess_rest_of(const bk_reader *reader, const guess_line *line, uint32_t shared) {
    BK_ASSERT(shared <= line->indent);
    BK_ASSERT(line->indent <= line->end - line->start);
    guess_rest rest = {.spaces = 0};
    if (shared == line->indent) return rest;
    guess_letters letters = guess_from(reader, line->start + shared, &line->near);
    for (uint32_t at = shared; at < line->indent; at += 1) {
        if (guess_next(&letters) == ' ') {
            rest.spaces += 1;
        } else {
            rest.tabs += 1;
        }
    }
    BK_ASSERT(rest.spaces + rest.tabs == line->indent - shared);
    return rest;
}

static uint32_t guess_shared(const bk_reader *reader, const guess_line *a, const guess_line *b) {
    const uint32_t least = a->indent < b->indent ? a->indent : b->indent;
    BK_ASSERT(least <= a->indent);
    if (least == 0) return 0;
    guess_letters a_letters = guess_from(reader, a->start, &a->near);
    guess_letters b_letters = guess_from(reader, b->start, &b->near);
    uint32_t shared = 0;
    while (shared < least && guess_next(&a_letters) == guess_next(&b_letters)) shared += 1;
    BK_ASSERT(shared <= least);
    return shared;
}

// Whether `b` goes after the first letter of a list that `a` starts, as
//   const a = 1,
//         b = 2;
static bool guess_is_alignment(
    const bk_reader *reader, const guess_line *a, const guess_line *b, uint32_t spaces) {
    BK_ASSERT(spaces > 0);
    BK_ASSERT(spaces <= b->indent);
    if (a->start == a->end) return false;
    if (guess_letter(reader, b, b->start + spaces) == ' ') return false;
    if (guess_letter(reader, a, a->end - 1U) != ',') return false;
    // The column of `a` is in units of UTF-16.
    const uint32_t start_unit = bk_line_start(reader, (bk_line){a->index}).of[BK_SUM_UNITS];
    const bk_unit unit = {start_unit + spaces - 1U};
    const bk_tree_sums place = bk_unit_find(reader, unit);
    if (place.of[BK_SUM_UNITS] != unit.at) return false;
    if (place.of[BK_SUM_BYTES] >= a->end) return false;
    return guess_letter(reader, a, place.of[BK_SUM_BYTES]) == ' ';
}

// `spacesDiff`: nothing when one of them has both spaces and tabs of its own.
static guess_change guess_compare(
    const bk_reader *reader, const guess_line *a, const guess_line *b) {
    const uint32_t shared = guess_shared(reader, a, b);
    const guess_rest a_rest = guess_rest_of(reader, a, shared);
    const guess_rest b_rest = guess_rest_of(reader, b, shared);
    BK_ASSERT(shared <= b->indent);
    BK_ASSERT(b->indent < b->end - b->start);
    guess_change change = {.spaces = 0};
    if (a_rest.spaces > 0 && a_rest.tabs > 0) return change;
    if (b_rest.spaces > 0 && b_rest.tabs > 0) return change;
    const uint32_t tabs = a_rest.tabs > b_rest.tabs ? a_rest.tabs - b_rest.tabs
                                                    : b_rest.tabs - a_rest.tabs;
    const uint32_t spaces = a_rest.spaces > b_rest.spaces ? a_rest.spaces - b_rest.spaces
                                                          : b_rest.spaces - a_rest.spaces;
    if (tabs == 0) {
        change.spaces = spaces;
        change.is_alignment = spaces > 0 && b_rest.spaces > 0 &&
                              guess_is_alignment(reader, a, b, b_rest.spaces);
    } else if (spaces % tabs == 0) {
        change.spaces = spaces / tabs;
    }
    return change;
}

// The size that most changes have, and the first of these when two have as many.
static uint32_t guess_size(const uint32_t counts[GUESS_SIZE_MAX + 1U], uint32_t usual) {
    static const uint8_t sizes[] = {2, 4, 6, 8, 3, 5, 7};
    uint32_t size = usual;
    uint32_t most = 0;
    for (uint32_t index = 0; index < sizeof(sizes); index += 1) {
        BK_ASSERT(sizes[index] <= GUESS_SIZE_MAX);
        if (counts[sizes[index]] <= most) continue;
        most = counts[sizes[index]];
        size = sizes[index];
    }
    // Text with two spaces also has changes of four, where it goes two levels at a time.
    const bool is_close = counts[2] > 0 && counts[4] > 0 && counts[2] * 3U >= counts[4] * 2U;
    BK_ASSERT(counts[4] <= BK_GUESS_LINES_MAX);
    return size == 4 && is_close ? 2U : size;
}

bk_guess bk_guess_indentation(const bk_reader *reader, bk_guess usual) {
    const uint32_t lines = bk_line_count(reader);
    BK_ASSERT(lines > 0);
    const uint32_t count = lines < BK_GUESS_LINES_MAX ? lines : BK_GUESS_LINES_MAX;
    uint32_t counts[GUESS_SIZE_MAX + 1U] = {0};
    uint32_t with_tabs = 0;
    uint32_t with_spaces = 0;
    guess_line previous = {.start = 0}; // The first one is compared with an empty line.
    bk_reader_seen seen = {.has_line = false};
    for (uint32_t index = 0; index < count; index += 1) {
        guess_line line;
        if (!guess_read(reader, index, &seen, &line)) continue;
        if (line.has_tabs) with_tabs += 1;
        if (!line.has_tabs && line.indent > 1) with_spaces += 1;
        BK_ASSERT(line.start + line.indent < line.end);
        const guess_change change = guess_compare(reader, &previous, &line);
        const bool is_usual = usual.is_inserting_spaces && usual.tab_size == change.spaces;
        if (change.is_alignment && !is_usual) continue;
        if (change.spaces <= GUESS_SIZE_MAX) counts[change.spaces] += 1;
        previous = line;
    }
    BK_ASSERT(with_tabs + with_spaces <= count);
    bk_guess guess = usual;
    if (with_tabs != with_spaces) guess.is_inserting_spaces = with_tabs < with_spaces;
    if (guess.is_inserting_spaces) guess.tab_size = guess_size(counts, usual.tab_size);
    return guess;
}

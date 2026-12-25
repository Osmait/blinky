#include "view/bracket_looks.h"

#include "base/arena.h"
#include "base/assert.h"
#include "language/bracket_find.h"
#include "language/bracket_pairs.h"
#include "text/blocks.h"
#include "text/document.h"
#include "text/marks.h"
#include "text/reader.h"
#include "view/line_rows.h"
#include "view/projection.h"
#include "view/row_marks.h"
#include "view/row_pieces.h"

#include <stdalign.h>
#include <stdbool.h>
#include <stddef.h>
#include <stdint.h>

#define SEEN_AHEAD_FIRST 512U
#define SEEN_AHEAD_SCREEN 4096U // Of code, about the 60 rows of a screen.
#define SEEN_AHEAD_MAX 16384U
#define SEEN_MIX 0x9E3779B97F4A7C15U

bk_bracket_seen bk_bracket_seen_create(bk_arena *arena) {
    BK_ASSERT(arena != NULL);
    const uint64_t size_bytes = sizeof(bk_bracket_mark) * (uint64_t)BK_BRACKET_SEEN_MAX;
    BK_ASSERT(size_bytes > 0);
    return (bk_bracket_seen){.marks = bk_arena_take(arena, size_bytes, alignof(bk_bracket_mark))};
}

void bk_bracket_seen_forget(bk_bracket_seen *seen) {
    BK_ASSERT(seen->marks != NULL);
    BK_ASSERT(seen->next <= seen->count);
    seen->count = 0;
    seen->next = 0;
    seen->start = 0;
    seen->end = 0;
}

void bk_bracket_seen_open(bk_bracket_seen *seen, const bk_bracket_looks *looks) {
    BK_ASSERT(looks->pairs != NULL);
    BK_ASSERT(looks->looks_count > 0);
    seen->looks = *looks;
    seen->next = 0;
    seen->asks = 0;
    if (seen->end > 0) return;
    // If some bracket changed, every row asks, and each question looks for where the pairs close.
    seen->ahead = seen->version == looks->pairs->version ? 0 : SEEN_AHEAD_SCREEN;
    seen->version = looks->pairs->version;
}

// Asks for the brackets from a place on. The rows of one line that changed ask for no more than
// them, and the ones of a whole screen need few questions.
static void seen_ask(bk_bracket_seen *seen, uint32_t start, uint32_t end) {
    BK_ASSERT(start < end);
    BK_ASSERT(seen->ahead <= SEEN_AHEAD_MAX);
    const bk_reader reader = bk_document_reader(seen->looks.pairs->document);
    const uint32_t left = bk_reader_end(&reader).of[BK_SUM_BYTES] - end;
    const uint32_t more = seen->ahead < left ? seen->ahead : left;
    const bk_bracket_range range = {.start = start, .end = end + more};
    bk_bracket_found_marks found = {.marks = seen->marks, .max = BK_BRACKET_SEEN_MAX};
    bk_bracket_find_marks(seen->looks.pairs, range, true, &found);
    seen->start = start;
    seen->end = range.end;
    seen->count = found.count;
    seen->next = 0;
    seen->asks += 1;
    if (found.has_more) seen->end = found.marks[found.count - 1U].at.end;
    seen->ahead = seen->ahead == 0 ? SEEN_AHEAD_FIRST : seen->ahead * 2U;
    if (seen->ahead > SEEN_AHEAD_MAX) seen->ahead = SEEN_AHEAD_MAX;
    // The question may read lines again.
    seen->version = seen->looks.pairs->version;
}

// The first bracket that ends after `at` and starts before `end`, or NULL.
static const bk_bracket_mark *seen_next(bk_bracket_seen *seen, uint32_t at, uint32_t end) {
    BK_ASSERT(at < end);
    BK_ASSERT(seen->next <= seen->count);
    uint32_t from = at;
    while (from < end) {
        const bool is_here = from >= seen->start && from < seen->end &&
                             seen->version == seen->looks.pairs->version;
        if (!is_here) seen_ask(seen, from, end);
        if (seen->next > 0 && seen->marks[seen->next - 1U].at.end > from) seen->next = 0;
        while (seen->next < seen->count && seen->marks[seen->next].at.end <= from) seen->next += 1;
        if (seen->next < seen->count) {
            const bk_bracket_mark *mark = &seen->marks[seen->next];
            return mark->at.start < end ? mark : NULL;
        }
        from = seen->end;
    }
    return NULL;
}

static uint32_t seen_look(const bk_bracket_seen *seen, const bk_bracket_mark *mark) {
    const bk_bracket_looks *looks = &seen->looks;
    if (mark->is_unexpected) return looks->look_unexpected;
    BK_ASSERT(mark->level >= 0);
    BK_ASSERT(mark->at.start < mark->at.end);
    BK_ASSERT(looks->looks_count > 0);
    const uint32_t level = looks->by_kind ? mark->level_same : (uint32_t)mark->level;
    return looks->look_first + (level % looks->looks_count);
}

// The brackets of a row, one in each call.
typedef struct seen_walk {
    const bk_bracket_row *row;
    uint32_t at; // Bytes of the text.
    uint32_t end;
} seen_walk;

static seen_walk seen_walk_open(const bk_bracket_row *row) {
    const bk_projection_line *own = &row->projection->line;
    const uint32_t joined = row->row->joined;
    BK_ASSERT(own->line == row->row->line);
    BK_ASSERT(row->bytes <= row->row->bytes);
    return (seen_walk){.row = row,
        .at = own->start + bk_line_rows_split(&own->rows, joined),
        .end = own->start + bk_line_rows_split(&own->rows, joined + row->bytes)};
}

static bool seen_walk_next(bk_bracket_seen *seen, seen_walk *walk, bk_row_mark *found) {
    BK_ASSERT(walk->row->projection != NULL);
    while (walk->at < walk->end) {
        const bk_bracket_mark *mark = seen_next(seen, walk->at, walk->end);
        if (mark == NULL) break;
        BK_ASSERT(mark->at.end > walk->at);
        walk->at = mark->at.end;
        const bk_mark_range range = {.start = mark->at.start, .end = mark->at.end};
        bk_row_decoration part;
        if (!bk_row_range_of(walk->row->projection, walk->row->row, range, &part)) continue;
        const uint32_t bytes = walk->row->bytes;
        if (part.range.start >= bytes) break;
        if (part.range.end > bytes) part.range.end = bytes;
        *found = (bk_row_mark){.range = part.range,
            .look = seen_look(seen, mark),
            .order = seen->looks.order,
            .kind = BK_ROW_MARK_TEXT};
        return true;
    }
    walk->at = walk->end;
    return false;
}

static uint64_t seen_mix(uint64_t number, uint32_t value) {
    const uint64_t mixed = (number ^ value) * SEEN_MIX;
    return mixed ^ (mixed >> 29U);
}

static uint64_t seen_mix_mark(uint64_t number, const bk_row_mark *mark) {
    BK_ASSERT(mark->range.start <= mark->range.end);
    BK_ASSERT(mark->kind == BK_ROW_MARK_TEXT);
    return seen_mix(seen_mix(seen_mix(number, mark->range.start), mark->range.end), mark->look);
}

// The number of a row before its first bracket.
static uint64_t seen_mix_first(const bk_bracket_seen *seen) {
    const uint64_t number = seen_mix(SEEN_MIX, (uint32_t)seen->looks.order);
    BK_ASSERT(seen->looks.pairs != NULL);
    return number;
}

uint64_t bk_bracket_seen_number(bk_bracket_seen *seen, const bk_bracket_row *row) {
    BK_ASSERT(seen->looks.pairs != NULL);
    BK_ASSERT(row->row != NULL);
    seen_walk walk = seen_walk_open(row);
    uint64_t number = seen_mix_first(seen);
    bk_row_mark mark;
    while (seen_walk_next(seen, &walk, &mark)) number = seen_mix_mark(number, &mark);
    BK_ASSERT(walk.at == walk.end);
    return number;
}

uint64_t bk_bracket_seen_mark(
    bk_bracket_seen *seen, const bk_bracket_row *row, bk_row_pieces *pieces) {
    BK_ASSERT(seen->looks.pairs != NULL);
    BK_ASSERT(row->row != NULL);
    seen_walk walk = seen_walk_open(row);
    uint64_t number = seen_mix_first(seen);
    bk_row_mark mark;
    while (seen_walk_next(seen, &walk, &mark)) {
        number = seen_mix_mark(number, &mark);
        bk_row_pieces_mark(pieces, &mark);
    }
    BK_ASSERT(walk.at == walk.end);
    return number;
}

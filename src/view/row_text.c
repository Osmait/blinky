#include "view/row_text.h"

#include "base/assert.h"
#include "base/grapheme.h"
#include "base/memory.h"
#include "base/units.h"
#include "base/utf8.h"
#include "edit/tokens.h"
#include "language/given_tokens.h"
#include "rules/grammar.h"
#include "text/document.h"
#include "text/reader.h"
#include "view/hints.h"
#include "view/line_rows.h"
#include "view/line_walk.h"
#include "view/projection.h"
#include "view/row_pieces.h"

#include <stdbool.h>
#include <stddef.h>
#include <stdint.h>

// Goes over a part of the line with its hints: some letters of the text, a hint, and so on.
typedef struct parts_walk {
    const bk_line_rows *rows;
    uint32_t at; // In the line with its hints.
    uint32_t end;
    uint32_t hint; // The first one that ends after `at`.
} parts_walk;

typedef struct row_part {
    uint32_t bytes;
    uint32_t hint; // `UINT32_MAX` if they are letters of the text.
    uint32_t from; // The byte of the hint, or of the line without hints.
} row_part;

static uint32_t row_hint_end(const bk_row_hint *hint) {
    BK_ASSERT(hint->bytes <= BK_HINT_BYTES_MAX);
    BK_ASSERT(hint->before <= UINT32_MAX - hint->at - hint->bytes);
    return hint->at + hint->before + hint->bytes;
}

// The first hint that ends at `at` or after it.
static uint32_t hint_first(const bk_line_rows *rows, uint32_t at) {
    uint32_t low = 0;
    uint32_t high = rows->hints_count;
    while (low < high) {
        const uint32_t middle = low + ((high - low) / 2U);
        if (row_hint_end(&rows->hints[middle]) < at) {
            low = middle + 1U;
        } else {
            high = middle;
        }
    }
    BK_ASSERT(low <= rows->hints_count);
    BK_ASSERT(low == 0 || row_hint_end(&rows->hints[low - 1U]) < at);
    return low;
}

static parts_walk parts_open(const bk_line_rows *rows, uint32_t at, uint32_t bytes) {
    BK_ASSERT(rows->rows_count > 0);
    BK_ASSERT(bytes <= UINT32_MAX - at);
    return (parts_walk){.rows = rows, .at = at, .end = at + bytes, .hint = hint_first(rows, at)};
}

static bool parts_next(parts_walk *walk, row_part *part) {
    const bk_line_rows *rows = walk->rows;
    BK_ASSERT(walk->at <= walk->end);
    if (walk->at == walk->end) return false;
    while (walk->hint < rows->hints_count && row_hint_end(&rows->hints[walk->hint]) <= walk->at) {
        walk->hint += 1;
    }
    uint32_t before = 0; // Of all the hints that are behind.
    if (walk->hint > 0) {
        const bk_row_hint *last = &rows->hints[walk->hint - 1U];
        before = last->before + last->bytes;
    }
    uint32_t end = walk->end;
    *part = (row_part){.hint = BK_LINE_ROWS_NO_HINT, .from = walk->at - before};
    if (walk->hint < rows->hints_count) {
        const bk_row_hint *hint = &rows->hints[walk->hint];
        const uint32_t start = hint->at + hint->before;
        const bool is_inside = start <= walk->at;
        const uint32_t stop = is_inside ? row_hint_end(hint) : start;
        if (is_inside) *part = (row_part){.hint = hint->index, .from = walk->at - start};
        if (stop < end) end = stop;
    }
    part->bytes = end - walk->at;
    BK_ASSERT(part->bytes > 0);
    walk->at = end;
    return true;
}

// Without the start of a letter that did not fit.
static uint32_t letters_whole(const uint8_t *text, uint32_t bytes) {
    uint32_t start = bytes;
    while (start > 0 && bk_utf8_is_tail(text[start - 1U])) start -= 1;
    BK_ASSERT(bytes - start < BK_UTF8_LETTER_BYTES_MAX);
    if (start == 0) return 0;
    const uint32_t letter = bk_utf8_letter_bytes(&text[start - 1U], bytes - start + 1U);
    BK_ASSERT(letter <= BK_UTF8_LETTER_BYTES_MAX);
    return letter == 0 ? start - 1U : bytes;
}

uint32_t bk_row_text_copy(
    const bk_projection *projection, const bk_view_row *row, uint8_t *to, uint32_t to_bytes) {
    const bk_projection_line *own = &projection->line;
    BK_ASSERT(own->is_valid);
    BK_ASSERT(own->line == row->line);
    const bk_reader reader = bk_document_reader(projection->document);
    const uint32_t bytes = row->bytes < to_bytes ? row->bytes : to_bytes;
    parts_walk walk = parts_open(&own->rows, row->joined, bytes);
    row_part part;
    uint32_t copied = 0;
    while (parts_next(&walk, &part)) {
        if (part.hint == BK_LINE_ROWS_NO_HINT) {
            const bk_byte place = {own->start + part.from};
            const uint64_t done = bk_reader_copy(&reader, place, &to[copied], part.bytes);
            BK_ASSERT(done == part.bytes);
        } else {
            const uint8_t *text = bk_hints_text(&projection->hints, part.hint);
            bk_memory_copy(&to[copied], &text[part.from], part.bytes);
        }
        copied += part.bytes;
    }
    BK_ASSERT(copied == bytes);
    return bytes == row->bytes ? bytes : letters_whole(to, bytes);
}

bk_chunk bk_row_text_chunk(
    const bk_projection *projection, const bk_view_row *row, uint32_t at, bool is_after) {
    const bk_projection_line *own = &projection->line;
    BK_ASSERT(own->is_valid);
    BK_ASSERT(own->line == row->line);
    if (at >= row->bytes && is_after) return (bk_chunk){.size_bytes = 0};
    if (at == 0 && !is_after) return (bk_chunk){.size_bytes = 0};
    if (at > row->bytes) at = row->bytes;
    // The part that has the byte after the place, or the one before.
    const uint32_t byte = is_after ? at : at - 1U;
    parts_walk walk = parts_open(&own->rows, row->joined + byte, row->bytes - byte);
    row_part part;
    const bool has_part = parts_next(&walk, &part);
    BK_ASSERT(has_part);
    const bool is_hint = part.hint != BK_LINE_ROWS_NO_HINT;
    if (is_after && is_hint) {
        const uint8_t *text = &bk_hints_text(&projection->hints, part.hint)[part.from];
        return (bk_chunk){.text = text, .size_bytes = part.bytes};
    }
    // Before: from where the part starts, or the row.
    uint32_t back = part.from + 1U;
    if (!is_hint && walk.hint > 0) back -= own->rows.hints[walk.hint - 1U].at;
    if (back > at) back = at;
    if (is_hint) {
        const uint8_t *text = bk_hints_text(&projection->hints, part.hint);
        return (bk_chunk){.text = &text[part.from + 1U - back], .size_bytes = back};
    }
    const bk_reader reader = bk_document_reader(projection->document);
    const bk_byte place = {own->start + part.from + (is_after ? 0 : 1U)};
    bk_chunk chunk = is_after ? bk_reader_chunk_after(&reader, place)
                              : bk_reader_chunk_before(&reader, place);
    const uint32_t most = is_after ? part.bytes : back;
    if (chunk.size_bytes > most) {
        if (!is_after) chunk.text += chunk.size_bytes - most;
        chunk.size_bytes = most;
    }
    BK_ASSERT(chunk.size_bytes > 0);
    return chunk;
}

uint32_t bk_row_text_fit(
    const bk_projection *projection, const bk_view_row *row, uint32_t bytes_max) {
    if (row->bytes <= bytes_max) return row->bytes;
    uint32_t bytes = bytes_max;
    while (bytes > 0) {
        const bk_chunk next = bk_row_text_chunk(projection, row, bytes, true);
        BK_ASSERT(next.size_bytes > 0);
        if (!bk_utf8_is_tail(next.text[0])) break;
        bytes -= 1;
    }
    BK_ASSERT(bytes_max - bytes < BK_UTF8_LETTER_BYTES_MAX);
    return bytes;
}

// Widths -----------------------------------------------------------------------------------------

typedef struct widths_walk {
    const bk_row_letters *own;
    uint64_t visible; // For the tabs, which do not know how wide the app made a hint.
    uint64_t width;
    uint32_t at;
    uint32_t hint;     // The first one that nobody has started.
    uint32_t hint_end; // Of the one before, in the row.
    bool is_rough;
} widths_walk;

// Some letters that are together: one, or a hint that is as wide as the app said.
typedef struct width_part {
    uint32_t start;
    uint32_t end;
    uint64_t left;
    uint64_t right;
} width_part;

static widths_walk widths_open(const bk_row_letters *letters) {
    const bk_view_row *row = letters->row;
    const bk_line_rows *rows = &letters->projection->line.rows;
    BK_ASSERT(letters->projection->line.line == row->line);
    BK_ASSERT(letters->bytes <= row->bytes);
    widths_walk walk = {.own = letters,
        .visible = row->width_before,
        .width = row->start_width,
        .hint = hint_first(rows, row->joined)};
    if (walk.hint == rows->hints_count) return walk;
    const bk_row_hint *hint = &rows->hints[walk.hint];
    if (hint->at + hint->before >= row->joined) return walk;
    // The row starts at its end, or in the middle of it.
    walk.hint_end = row_hint_end(hint) - row->joined;
    walk.hint += 1;
    return walk;
}

// Goes over a hint that has its own width, if there is one at this place.
static bool widths_hint(widths_walk *walk, width_part *part) {
    const bk_row_letters *own = walk->own;
    const bk_line_rows *rows = &own->projection->line.rows;
    BK_ASSERT(walk->at <= own->bytes);
    if (walk->hint == rows->hints_count) return false;
    const bk_row_hint *hint = &rows->hints[walk->hint];
    BK_ASSERT(hint->at + hint->before >= own->row->joined + walk->at);
    if (hint->at + hint->before > own->row->joined + walk->at) return false;
    walk->hint += 1;
    walk->hint_end = walk->at + hint->bytes;
    const uint32_t width = bk_hints_entry(&own->projection->hints, hint->index)->width;
    if (width == 0) return false;
    if (hint->bytes > 0) {
        const uint8_t *text = bk_hints_text(&own->projection->hints, hint->index);
        walk->visible += bk_line_text_width(
            &own->projection->rules, text, hint->bytes, walk->visible, &walk->is_rough);
    }
    // The part of it that was cut has the same width.
    if (walk->hint_end > own->bytes) walk->hint_end = own->bytes;
    *part = (width_part){.start = walk->at,
        .end = walk->hint_end,
        .left = walk->width,
        .right = walk->width + width};
    walk->at = part->end;
    walk->width = part->right;
    return true;
}

// Where the letters that are together end: at the next hint, or at the end of this one.
static uint32_t widths_stop(const widths_walk *walk) {
    const bk_row_letters *own = walk->own;
    const bk_line_rows *rows = &own->projection->line.rows;
    uint32_t stop = own->bytes;
    if (walk->hint < rows->hints_count) {
        const bk_row_hint *hint = &rows->hints[walk->hint];
        const uint32_t start = hint->at + hint->before - own->row->joined;
        if (start < stop) stop = start;
    }
    if (walk->hint_end > walk->at && walk->hint_end < stop) stop = walk->hint_end;
    BK_ASSERT(stop > walk->at);
    BK_ASSERT(stop <= own->bytes);
    return stop;
}

static bool widths_next(widths_walk *walk, width_part *part) {
    const bk_row_letters *own = walk->own;
    const bool is_end = walk->at == own->bytes;
    // Where two rows meet, a hint without letters is in the second one.
    if (is_end && (own->bytes < own->row->bytes || !own->row->is_last)) return false;
    if (widths_hint(walk, part)) return true;
    if (is_end) return false;
    const uint8_t *text = &own->text[walk->at];
    const uint32_t bytes = bk_line_letter_bytes(text, widths_stop(walk) - walk->at);
    const uint64_t width = bk_line_letter_width(
        &own->projection->rules, text, bytes, walk->visible, &walk->is_rough);
    BK_ASSERT(bytes > 0);
    *part = (width_part){.start = walk->at,
        .end = walk->at + bytes,
        .left = walk->width,
        .right = walk->width + width};
    walk->at += bytes;
    walk->visible += width;
    walk->width += width;
    return true;
}

// Goes on from the last question.
static widths_walk widths_open_near(const bk_row_letters *letters, const bk_row_near *near) {
    BK_ASSERT(near->is_there);
    BK_ASSERT(near->at <= near->asked);
    return (widths_walk){.own = letters,
        .visible = near->visible,
        .width = near->width,
        .at = near->at,
        .hint = near->hint,
        .hint_end = near->hint_end,
        .is_rough = near->is_rough};
}

// Whether a place is between two letters for sure, by the two code points at its sides. One that is
// not may be between two letters too.
static bool widths_is_apart(const bk_row_letters *letters, uint32_t at) {
    const uint8_t *text = letters->text;
    BK_ASSERT(at > 0);
    BK_ASSERT(at <= letters->bytes);
    if (at == letters->bytes) return true;
    if (bk_utf8_is_tail(text[at])) return false;
    uint32_t before = at - 1U;
    while (before > 0 && bk_utf8_is_tail(text[before])) before -= 1;
    return bk_grapheme_is_apart(bk_utf8_point(&text[before]), bk_utf8_point(&text[at]));
}

// Measures at once all the letters up to a place, if nothing else is between them.
static void widths_jump(widths_walk *walk, uint32_t at) {
    const bk_row_letters *letters = walk->own;
    const bk_projection *projection = letters->projection;
    BK_ASSERT(letters->bytes <= letters->row->bytes);
    if (projection->line.rows.hints_count > 0 || walk->at >= at || at > letters->bytes) return;
    if (!widths_is_apart(letters, at)) return;
    const uint64_t width = bk_line_text_width(&projection->rules, &letters->text[walk->at],
        at - walk->at, walk->visible, &walk->is_rough);
    walk->visible += width;
    walk->width += width;
    walk->at = at;
    BK_ASSERT(walk->hint == 0);
}

uint64_t bk_row_width_near(
    const bk_row_letters *letters, uint32_t at, bk_row_near *near, bool *is_rough) {
    BK_ASSERT(at <= letters->row->bytes);
    BK_ASSERT(is_rough != NULL);
    const bool is_after = near->is_there && near->asked <= at;
    widths_walk walk = is_after ? widths_open_near(letters, near) : widths_open(letters);
    widths_jump(&walk, at);
    // The letter that has the byte is measured again by the next one, which may ask for the same.
    widths_walk before = walk;
    width_part part;
    while (walk.at < at && widths_next(&walk, &part)) {
        if (part.end <= at) before = walk;
    }
    *near = (bk_row_near){.visible = before.visible,
        .width = before.width,
        .asked = at,
        .at = before.at,
        .hint = before.hint,
        .hint_end = before.hint_end,
        .is_there = true,
        .is_rough = walk.is_rough};
    *is_rough = *is_rough || walk.is_rough;
    return before.width;
}

uint64_t bk_row_width_before(const bk_row_letters *letters, uint32_t at, bool *is_rough) {
    BK_ASSERT(at <= letters->row->bytes);
    bk_row_near near = {.is_there = false};
    const uint64_t width = bk_row_width_near(letters, at, &near, is_rough);
    BK_ASSERT(near.is_there);
    return width;
}

static uint64_t widths_finish(widths_walk *walk, bool *is_rough) {
    const bk_row_letters *letters = walk->own;
    width_part part;
    BK_ASSERT(letters->text != NULL || letters->bytes == 0);
    BK_ASSERT(is_rough != NULL);
    if (letters->projection->line.rows.hints_count == 0 && walk->at < letters->bytes) {
        // Nothing else is between the letters, so all of them are measured at once.
        const uint32_t left = letters->bytes - walk->at;
        walk->width += bk_line_text_width(&letters->projection->rules, &letters->text[walk->at],
            left, walk->visible, &walk->is_rough);
        walk->at = letters->bytes;
    }
    while (widths_next(walk, &part)) BK_ASSERT(part.left <= part.right);
    *is_rough = *is_rough || walk->is_rough;
    return walk->width;
}

uint64_t bk_row_width(const bk_row_letters *letters, bool *is_rough) {
    widths_walk walk = widths_open(letters);
    BK_ASSERT(walk.at == 0);
    BK_ASSERT(walk.own == letters);
    return widths_finish(&walk, is_rough);
}

uint64_t bk_row_width_rest(const bk_row_letters *letters, const bk_row_near *near, bool *is_rough) {
    widths_walk walk = near->is_there ? widths_open_near(letters, near) : widths_open(letters);
    BK_ASSERT(walk.at <= letters->bytes);
    BK_ASSERT(walk.own == letters);
    return widths_finish(&walk, is_rough);
}

uint32_t bk_row_at_width(const bk_row_letters *letters, uint64_t width, bool *is_rough) {
    BK_ASSERT(letters->text != NULL || letters->bytes == 0);
    BK_ASSERT(is_rough != NULL);
    widths_walk walk = widths_open(letters);
    width_part part;
    uint32_t at = 0;
    while (walk.width < width && widths_next(&walk, &part)) {
        const bool is_left = width < part.right && width - part.left < part.right - width;
        at = is_left ? part.start : part.end;
    }
    *is_rough = *is_rough || walk.is_rough;
    return at;
}

uint32_t bk_row_letters_copy(const bk_row_letters *letters, uint32_t first, bk_row_letter *to,
    uint32_t to_max, bool *is_rough) {
    BK_ASSERT(to != NULL || to_max == 0);
    BK_ASSERT(is_rough != NULL);
    widths_walk walk = widths_open(letters);
    width_part part;
    uint32_t count = 0;
    while (widths_next(&walk, &part)) {
        if (count >= first && count - first < to_max) {
            to[count - first] = (bk_row_letter){.range = {.start = part.start, .end = part.end},
                .left = part.left,
                .right = part.right};
        }
        count += 1;
    }
    *is_rough = *is_rough || walk.is_rough;
    return count;
}

// Colours ----------------------------------------------------------------------------------------

static const bk_given_values no_values = {.of = {BK_GIVEN_NONE, BK_GIVEN_NONE}};

static void token_add(
    bk_row_tokens *to, uint32_t end, uint32_t type, const bk_given_values *values) {
    BK_ASSERT(to->count_max > 0);
    BK_ASSERT(to->count == 0 || to->ends[to->count - 1U] < end);
    if (to->count == to->count_max) {
        to->ends[to->count - 1U] = end;
        to->left_out += 1;
        return;
    }
    to->ends[to->count] = end;
    to->types[to->count] = type;
    to->values[to->count] = values == NULL ? no_values : *values;
    to->count += 1;
}

static void line_token_add(
    bk_row_tokens *to, uint32_t end, const bk_line_tokens *line, uint32_t token) {
    BK_ASSERT(token < line->count);
    BK_ASSERT(end > 0);
    token_add(
        to, end, line->tokens[token].type, line->values == NULL ? NULL : &line->values[token]);
}

bk_row_range bk_row_text_range(
    const bk_projection *projection, const bk_view_row *row, uint32_t bytes) {
    BK_ASSERT(projection->line.line == row->line);
    BK_ASSERT(bytes <= row->bytes);
    bk_row_range range = {.start = 0};
    parts_walk walk = parts_open(&projection->line.rows, row->joined, bytes);
    row_part part;
    bool is_first = true;
    while (parts_next(&walk, &part)) {
        if (part.hint != BK_LINE_ROWS_NO_HINT) continue;
        if (is_first) range.start = part.from;
        is_first = false;
        range.end = part.from + part.bytes;
    }
    return range;
}

void bk_row_text_tokens(const bk_projection *projection, const bk_view_row *row,
    const bk_line_tokens *line, uint32_t bytes, bk_row_tokens *to) {
    BK_ASSERT(projection->line.line == row->line);
    BK_ASSERT(bytes <= row->bytes);
    to->count = 0;
    parts_walk walk = parts_open(&projection->line.rows, row->joined, bytes);
    row_part part;
    uint32_t at = 0;
    while (parts_next(&walk, &part)) {
        if (part.hint != BK_LINE_ROWS_NO_HINT) {
            token_add(to, at + part.bytes, BK_INDEX_NONE, NULL);
            at += part.bytes;
            continue;
        }
        const uint32_t end = part.from + part.bytes;
        BK_ASSERT(line->tokens[0].start == 0);
        uint32_t token = bk_tokens_at(line->tokens, line->count, part.from);
        for (; token + 1U < line->count && line->tokens[token + 1U].start < end; token += 1) {
            line_token_add(to, at + line->tokens[token + 1U].start - part.from, line, token);
        }
        line_token_add(to, at + part.bytes, line, token);
        at += part.bytes;
    }
    BK_ASSERT(at == bytes);
}

// Hints ------------------------------------------------------------------------------------------

uint64_t bk_row_text_hints(
    const bk_projection *projection, const bk_view_row *row, uint32_t bytes, bk_row_pieces *to) {
    const bk_line_rows *rows = &projection->line.rows;
    BK_ASSERT(projection->line.line == row->line);
    BK_ASSERT(bytes <= row->bytes);
    const uint32_t row_end = row->joined + bytes;
    const bool has_end = row->is_last && bytes == row->bytes;
    uint64_t widths = 0;
    for (uint32_t at = hint_first(rows, row->joined); at < rows->hints_count; at += 1) {
        const bk_row_hint *hint = &rows->hints[at];
        const uint32_t start = hint->at + hint->before;
        // Where two rows meet, the one that has no letters is in the second one.
        if (start > row_end || (start == row_end && !has_end)) break;
        const uint32_t end = row_hint_end(hint);
        const bool is_empty = hint->bytes == 0;
        bk_row_mark mark = {.look = bk_hints_look(&projection->hints, hint->index),
            .order = INT32_MIN,
            .kind = is_empty ? BK_ROW_MARK_WIDTH : BK_ROW_MARK_TEXT};
        mark.range.start = start > row->joined ? start - row->joined : 0;
        mark.range.end = (end < row_end ? end : row_end) - row->joined;
        bk_row_pieces_mark(to, &mark);
        const uint32_t width = bk_hints_entry(&projection->hints, hint->index)->width;
        if (width == 0) continue;
        // FNV-1a, by numbers.
        if (widths == 0) widths = 14695981039346656037ULL;
        widths = (widths ^ (((uint64_t)start << 32U) | width)) * 1099511628211ULL;
    }
    return widths;
}

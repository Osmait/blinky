#define BLK_UNSTABLE
#include "vim/lines.h"

#include "base/assert.h"
#include "base/grapheme.h"
#include "base/memory.h"
#include "base/utf8.h"

#include "blinky.h"
#include "vim/edits.h"
#include "vim/near.h"
#include "vim/scratch.h"
#include "vim/structs.h"

#include <stdbool.h>
#include <stddef.h>
#include <stdint.h>

/// How far before a line the piece of the one before it is looked for.
#define LINES_BACK_BYTES 4096U

static const blk_text *lines_text(const bk_vim_window *window) {
    BK_ASSERT(window->buffer != NULL);
    BK_ASSERT(window->buffer->document != NULL);
    return blk_document_text(window->buffer->document);
}

uint32_t bk_vim_rows(const bk_vim_window *window) {
    const blk_place end = blk_text_end(lines_text(window));
    BK_ASSERT(end.line < UINT32_MAX);
    return (uint32_t)end.line + 1U;
}

uint32_t bk_vim_row_last(const bk_vim_window *window) {
    const uint32_t rows = bk_vim_rows(window);
    BK_ASSERT(rows > 0);
    return rows - 1U;
}

uint32_t bk_vim_row_last_written(const bk_vim_window *window) {
    const uint32_t last = bk_vim_row_last(window);
    const bool is_after = last > 0 && bk_vim_line_size(window, last) == 0;
    BK_ASSERT(window->buffer != NULL);
    return is_after ? last - 1U : last;
}

uint32_t bk_vim_size(const bk_vim_window *window) {
    const blk_place end = blk_text_end(lines_text(window));
    BK_ASSERT(end.byte < BK_VIM_NOWHERE);
    return (uint32_t)end.byte;
}

typedef struct lines_part {
    uint32_t start;
    uint32_t end;
} lines_part;

void bk_vim_letters_moved(struct blk_vim *vim) {
    BK_ASSERT(vim != NULL);
    BK_ASSERT(vim->letters_turn < UINT64_MAX);
    vim->letters_turn += 1;
}

/// Keeps the piece that has a byte, from it on. False at the end of the text, or inside of a
/// letter.
static bool lines_from(const bk_vim_window *window, bk_vim_line_found *last, uint32_t at) {
    const uint8_t *letters = NULL;
    uint64_t bytes = 0;
    BK_ASSERT(at <= last->text_size);
    if (at >= last->letters_start && at < last->letters_end) return true;
    if (blk_text_chunk(lines_text(window), at, &letters, &bytes) != BLK_OK) return false;
    if (bytes == 0) return false;
    last->letters = letters;
    last->letters_start = at;
    last->letters_end = at + (uint32_t)bytes;
    BK_ASSERT(last->letters_end <= last->text_size);
    return true;
}

/// The line after the last one that was found, which exists.
static void lines_go_on(const bk_vim_window *window, bk_vim_line_found *last) {
    const uint32_t size = last->text_size;
    BK_ASSERT(last->is_known);
    BK_ASSERT(last->end < size);
    last->row += 1;
    last->start = last->end + 1U;
    uint32_t at = last->start;
    while (at < size) {
        const bool is_read = lines_from(window, last, at);
        BK_ASSERT(is_read);
        const uint32_t left = last->letters_end - at;
        const uint64_t found = bk_utf8_find_byte(
            last->letters + (at - last->letters_start), left, '\n');
        at += (uint32_t)found;
        if (found < left) break;
    }
    last->end = at;
}

/// The line before the last one that was found. False if it does not start in the same piece.
static bool lines_go_back(const bk_vim_window *window, bk_vim_line_found *last) {
    BK_ASSERT(last->is_known);
    BK_ASSERT(last->start > 0);
    const uint32_t end = last->start - 1U;
    const uint32_t from = end > LINES_BACK_BYTES ? end - LINES_BACK_BYTES : 0U;
    const bool is_here = end >= last->letters_start && end <= last->letters_end;
    if (!is_here && !lines_from(window, last, from)) return false;
    if (end < last->letters_start || end > last->letters_end) return false;
    const uint8_t *letters = last->letters;
    uint32_t start = end;
    while (start > last->letters_start && letters[start - 1U - last->letters_start] != '\n') {
        start -= 1;
    }
    if (start == last->letters_start && start > 0) {
        last->letters_end = last->letters_start; // It starts before: next time it is read again.
        return false;
    }
    last->row -= 1;
    last->start = start;
    last->end = end;
    return true;
}

static lines_part lines_find(const bk_vim_window *window, uint32_t row) {
    bk_vim_line_found *last = &window->buffer->line_found;
    const uint64_t version = bk_vim_version(window);
    if (last->letters_turn != window->vim->letters_turn) {
        last->letters_turn = window->vim->letters_turn;
        last->letters_start = 0; // They are read again.
        last->letters_end = 0;
    }
    if (last->is_known && last->version == version) {
        if (last->row == row) return (lines_part){.start = last->start, .end = last->end};
        if (row == last->row + 1U) {
            lines_go_on(window, last);
            return (lines_part){.start = last->start, .end = last->end};
        }
        if (row + 1U == last->row && lines_go_back(window, last)) {
            return (lines_part){.start = last->start, .end = last->end};
        }
    }
    uint64_t start = 0;
    uint64_t end = 0;
    const blk_result found = blk_text_line(lines_text(window), row, &start, &end);
    BK_ASSERT(found == BLK_OK);
    BK_ASSERT(start <= end);
    BK_ASSERT(end < BK_VIM_NOWHERE);
    *last = (bk_vim_line_found){.version = version,
        .row = row,
        .start = (uint32_t)start,
        .end = (uint32_t)end,
        .text_size = bk_vim_size(window),
        .letters_turn = window->vim->letters_turn,
        .is_known = true};
    return (lines_part){.start = last->start, .end = last->end};
}

bk_vim_text bk_vim_line(const bk_vim_window *window, uint32_t row) {
    const lines_part line = lines_find(window, row);
    const uint32_t size = line.end - line.start;
    if (size == 0) return (bk_vim_text){0};
    const uint8_t *letters = NULL;
    uint64_t letters_bytes = 0;
    const blk_result read = blk_text_chunk(
        lines_text(window), line.start, &letters, &letters_bytes);
    BK_ASSERT(read == BLK_OK);
    if (letters_bytes >= size) return (bk_vim_text){.bytes = letters, .size = size};
    bk_vim_scratch *scratch = &window->vim->scratch;
    const bk_vim_copied wanted = {.document = window->buffer->document,
        .version = bk_vim_version(window),
        .start = line.start,
        .size = size};
    const uint8_t *copy = bk_vim_scratch_copy(scratch, &wanted);
    if (copy == NULL) {
        copy = bk_vim_copy(window, line.start, line.end).bytes;
        if (copy == NULL) return (bk_vim_text){.is_cut = true};
        bk_vim_scratch_copied(scratch, &wanted, copy);
    }
    return (bk_vim_text){.bytes = copy, .size = size};
}

uint32_t bk_vim_line_top(
    const bk_vim_window *window, uint32_t row, uint8_t *bytes, uint32_t bytes_max) {
    const lines_part line = lines_find(window, row);
    const bk_vim_line_found *last = &window->buffer->line_found;
    const uint32_t size = line.end - line.start;
    const uint32_t count = size < bytes_max ? size : bytes_max;
    BK_ASSERT(bytes_max > 0);
    if (count == 0) return 0;
    if (line.start >= last->letters_start && line.start + count <= last->letters_end) {
        bk_memory_copy(bytes, last->letters + (line.start - last->letters_start), count);
        return count;
    }
    uint64_t copied = 0;
    const blk_result read = blk_text_read(lines_text(window), line.start, bytes, count, &copied);
    BK_ASSERT(read == BLK_OK);
    BK_ASSERT(copied == count);
    return count;
}

uint32_t bk_vim_line_start(const bk_vim_window *window, uint32_t row) {
    const lines_part line = lines_find(window, row);
    BK_ASSERT(line.start <= line.end);
    return line.start;
}

uint32_t bk_vim_line_end(const bk_vim_window *window, uint32_t row) {
    const lines_part line = lines_find(window, row);
    BK_ASSERT(line.start <= line.end);
    return line.end;
}

uint32_t bk_vim_line_size(const bk_vim_window *window, uint32_t row) {
    const lines_part line = lines_find(window, row);
    BK_ASSERT(line.start <= line.end);
    return line.end - line.start;
}

uint32_t bk_vim_break_after(const bk_vim_window *window, uint32_t byte) {
    uint64_t at = byte;
    const uint8_t *letters = NULL;
    uint64_t letters_bytes = 0;
    while (blk_text_chunk(lines_text(window), at, &letters, &letters_bytes) == BLK_OK) {
        if (letters_bytes == 0) break;
        const uint64_t found = bk_utf8_find_byte(letters, letters_bytes, '\n');
        BK_ASSERT(found <= letters_bytes);
        at += found;
        if (found < letters_bytes) break;
    }
    BK_ASSERT(at < BK_VIM_NOWHERE);
    return (uint32_t)at;
}

uint32_t bk_vim_line_next(const bk_vim_window *window, uint32_t row) {
    const uint32_t end = bk_vim_line_end(window, row);
    const uint32_t size = bk_vim_size(window);
    BK_ASSERT(end <= size);
    return end < size ? end + 1U : size;
}

uint32_t bk_vim_byte_of(const bk_vim_window *window, bk_vim_place place) {
    const lines_part line = lines_find(window, place.row);
    BK_ASSERT(place.column <= line.end - line.start);
    return line.start + place.column;
}

/// A place in the last line that was looked for, or where the next one starts: most of them are,
/// and they need no search in the document. False if it is not there, or it is inside of a letter.
static bool lines_place_near(const bk_vim_window *window, uint32_t at, bk_vim_place *place) {
    const bk_vim_line_found *last = &window->buffer->line_found;
    BK_ASSERT(at <= bk_vim_size(window));
    BK_ASSERT(!last->is_known || last->start <= last->end);
    if (!last->is_known || at < last->start || at > last->end + 1U) return false;
    if (last->version != bk_vim_version(window)) return false;
    if (at == last->end + 1U) {
        *place = (bk_vim_place){.row = last->row + 1U};
        return true;
    }
    if (at > last->start && at < last->end) {
        const uint8_t *letters = NULL;
        uint64_t letters_bytes = 0;
        const blk_result read = blk_text_chunk(lines_text(window), at, &letters, &letters_bytes);
        BK_ASSERT(read == BLK_OK);
        BK_ASSERT(letters_bytes > 0);
        if (bk_utf8_is_tail(letters[0])) return false;
    }
    *place = (bk_vim_place){.row = last->row, .column = at - last->start};
    return true;
}

bk_vim_place bk_vim_place_of(const bk_vim_window *window, uint32_t byte) {
    blk_place place = {0};
    bk_vim_place found = {0};
    const uint32_t size = bk_vim_size(window);
    uint32_t at = byte < size ? byte : size;
    if (lines_place_near(window, at, &found)) return found;
    // A place that was counted may be inside of a letter. Its start is at most three bytes before.
    while (blk_text_place(lines_text(window), at, &place) != BLK_OK) {
        BK_ASSERT(at > 0);
        at -= 1;
    }
    const uint32_t start = bk_vim_line_start(window, (uint32_t)place.line);
    BK_ASSERT(at >= start);
    found = (bk_vim_place){.row = (uint32_t)place.line, .column = at - start};
    return found;
}

bk_vim_text bk_vim_copy(const bk_vim_window *window, uint32_t start, uint32_t end) {
    BK_ASSERT(start <= end);
    uint8_t *bytes = bk_vim_scratch_take(&window->vim->scratch, (uint64_t)end - start);
    if (bytes == NULL || start == end) return (bk_vim_text){0};
    uint64_t copied = 0;
    const blk_result read = blk_text_read(lines_text(window), start, bytes, end - start, &copied);
    BK_ASSERT(read == BLK_OK);
    BK_ASSERT(copied == end - start);
    return (bk_vim_text){.bytes = bytes, .size = end - start};
}

bool bk_vim_place_is_before(bk_vim_place a, bk_vim_place b) {
    const bool is_before = a.row < b.row || (a.row == b.row && a.column < b.column);
    BK_ASSERT(!is_before || a.row <= b.row);
    BK_ASSERT(!is_before || !bk_vim_place_is(a, b));
    return is_before;
}

bool bk_vim_place_is(bk_vim_place a, bk_vim_place b) {
    return a.row == b.row && a.column == b.column;
}

static uint32_t lines_letter_start(bk_vim_text line, uint32_t at) {
    BK_ASSERT(at <= line.size);
    uint32_t start = at;
    while (start > 0 && start < line.size && bk_utf8_is_tail(line.bytes[start])) start -= 1;
    BK_ASSERT(at - start < 4);
    return start;
}

bk_vim_place bk_vim_on_letter(const bk_vim_window *window, bk_vim_place place) {
    const uint32_t last = bk_vim_row_last(window);
    const uint32_t row = place.row < last ? place.row : last;
    bk_vim_near line = bk_vim_near_open(window, row);
    if (line.size == 0) return (bk_vim_place){.row = row};
    const uint32_t column = place.column >= line.size ? bk_vim_near_before(&line, line.size)
                                                      : bk_vim_near_grapheme(&line, place.column);
    BK_ASSERT(row <= last);
    BK_ASSERT(column < line.size);
    return (bk_vim_place){.row = row, .column = column};
}

bk_vim_place bk_vim_in_line(const bk_vim_window *window, bk_vim_place place) {
    const uint32_t last = bk_vim_row_last(window);
    const uint32_t row = place.row < last ? place.row : last;
    bk_vim_near line = bk_vim_near_open(window, row);
    BK_ASSERT(row <= last);
    if (place.column >= line.size) return (bk_vim_place){.row = row, .column = line.size};
    const uint32_t column = bk_vim_near_grapheme(&line, place.column);
    BK_ASSERT(column < line.size);
    return (bk_vim_place){.row = row, .column = column};
}

uint32_t bk_vim_byte_on_letter(const bk_vim_window *window, bk_vim_place place) {
    const bk_vim_place on = bk_vim_on_letter(window, place);
    BK_ASSERT(on.row <= place.row);
    return bk_vim_byte_of(window, on);
}

uint32_t bk_vim_letter_at(const bk_vim_window *window, bk_vim_place place) {
    bk_vim_near line = bk_vim_near_open(window, place.row);
    if (place.column >= line.size) return BK_VIM_NOWHERE;
    const uint32_t letter = bk_vim_near_letter(&line, place.column);
    BK_ASSERT(letter != BK_VIM_NOWHERE);
    return letter;
}

uint32_t bk_vim_letter_after(const bk_vim_window *window, bk_vim_place place) {
    bk_vim_near line = bk_vim_near_open(window, place.row);
    const uint32_t after = bk_vim_near_after(&line, place.column);
    BK_ASSERT(after > place.column || after == line.size);
    return after;
}

uint32_t bk_vim_letter_before(const bk_vim_window *window, bk_vim_place place) {
    bk_vim_near line = bk_vim_near_open(window, place.row);
    BK_ASSERT(place.column <= line.size);
    const uint32_t before = bk_vim_near_before(&line, place.column);
    BK_ASSERT(before < place.column || place.column == 0);
    return before;
}

void bk_vim_letter_edges(
    const bk_vim_window *window, bk_vim_place place, uint32_t *first, uint32_t *last) {
    const uint32_t tab_size = bk_vim_tab_size(window);
    bk_vim_near line = bk_vim_near_open(window, place.row);
    BK_ASSERT(place.column <= line.size);
    *first = bk_vim_near_columns(&line, place.column, tab_size);
    *last = *first;
    if (place.column < line.size) {
        *last += bk_vim_near_width(&line, place.column, *first, tab_size) - 1U;
    }
    BK_ASSERT(*first <= *last);
}

uint32_t bk_vim_cursor_column(const bk_vim_window *window, bk_vim_place place) {
    uint32_t first = 0;
    uint32_t last = 0;
    BK_ASSERT(window->buffer != NULL);
    bk_vim_letter_edges(window, place, &first, &last);
    BK_ASSERT(first <= last);
    return bk_vim_letter_at(window, place) == '\t' ? last : first;
}

uint32_t bk_vim_columns_at(const bk_vim_window *window, bk_vim_place place) {
    bk_vim_near line = bk_vim_near_open(window, place.row);
    const uint32_t columns = bk_vim_near_columns(&line, place.column, bk_vim_tab_size(window));
    BK_ASSERT(place.column == 0 || columns > 0);
    return columns;
}

uint32_t bk_vim_columns_in(const bk_vim_window *window, uint32_t row) {
    bk_vim_near line = bk_vim_near_open(window, row);
    const uint32_t columns = bk_vim_near_columns(&line, line.size, bk_vim_tab_size(window));
    BK_ASSERT(line.size == 0 || columns > 0);
    return columns;
}

uint32_t bk_vim_indent_in(const bk_vim_window *window, uint32_t row) {
    bk_vim_near line = bk_vim_near_open(window, row);
    const uint32_t blanks = bk_vim_near_blanks(&line);
    const uint32_t columns = bk_vim_near_columns(&line, blanks, bk_vim_tab_size(window));
    BK_ASSERT(columns >= blanks);
    return columns;
}

bk_vim_text bk_vim_line_head(const bk_vim_window *window, uint32_t row) {
    bk_vim_near line = bk_vim_near_open(window, row);
    // One letter more, so that who cuts the message sees that there was something else.
    const uint32_t most = BK_VIM_LINE_BYTES + BK_UTF8_LETTER_BYTES_MAX;
    const uint32_t size = line.size > most ? bk_vim_near_start(&line, most) : line.size;
    BK_ASSERT(size <= line.size);
    BK_ASSERT(size <= most);
    return bk_vim_copy(window, line.start, line.start + size);
}

uint32_t bk_vim_first_letter(const bk_vim_window *window, uint32_t row) {
    bk_vim_near line = bk_vim_near_open(window, row);
    const uint32_t blanks = bk_vim_near_blanks(&line);
    BK_ASSERT(blanks <= line.size);
    return blanks;
}

uint32_t bk_vim_first_column(const bk_vim_window *window, uint32_t row) {
    bk_vim_near line = bk_vim_near_open(window, row);
    const uint32_t blanks = bk_vim_near_blanks(&line);
    BK_ASSERT(blanks <= line.size);
    return blanks == line.size ? bk_vim_near_before(&line, line.size) : blanks;
}

uint32_t bk_vim_last_column(const bk_vim_window *window, uint32_t row) {
    bk_vim_near line = bk_vim_near_open(window, row);
    const uint32_t last = bk_vim_near_before(&line, line.size);
    BK_ASSERT(last <= line.size);
    return last;
}

uint32_t bk_vim_tab_size(const bk_vim_window *window) {
    BK_ASSERT(window->buffer != NULL);
    const uint32_t size = window->buffer->options.tab_size;
    return size == 0 ? 8U : size;
}

uint32_t bk_vim_column_byte(
    const bk_vim_window *window, uint32_t row, uint32_t column, bool past_end) {
    bk_vim_near line = bk_vim_near_open(window, row);
    const uint32_t at = bk_vim_near_at_column(&line, column, bk_vim_tab_size(window), past_end);
    BK_ASSERT(at <= line.size);
    return at;
}

uint32_t bk_vim_step_after(bk_vim_text line, uint32_t at) {
    if (at >= line.size) return line.size;
    uint32_t next = lines_letter_start(line, at);
    bk_grapheme state = {0};
    while (next < line.size) {
        const uint8_t byte = line.bytes[next];
        const uint32_t point = byte < 0x80U ? byte : bk_utf8_point(line.bytes + next);
        if (bk_grapheme_next(&state, point) && next > at) break;
        next += byte < 0x80U ? 1U : bk_utf8_point_bytes(point);
        // Two letters of ASCII are never one, but for `\r\n`, and a line has no `\n`.
        if (byte < 0x80U && next < line.size && line.bytes[next] < 0x80U) break;
    }
    BK_ASSERT(next > at);
    BK_ASSERT(next <= line.size);
    return next;
}

uint32_t bk_vim_step_before(bk_vim_text line, uint32_t at) {
    BK_ASSERT(at <= line.size);
    if (at == 0) return 0;
    const uint32_t end = lines_letter_start(line, at);
    if (end == 0) return 0;
    uint32_t start = lines_letter_start(line, end - 1U);
    // Back to where two letters are apart for sure, and from there on to the last one.
    while (start > 0) {
        const uint32_t before = lines_letter_start(line, start - 1U);
        if (bk_grapheme_is_apart(
                bk_utf8_point(line.bytes + before), bk_utf8_point(line.bytes + start))) {
            break;
        }
        start = before;
    }
    uint32_t next = bk_vim_step_after(line, start);
    while (next < end) {
        start = next;
        next = bk_vim_step_after(line, start);
    }
    BK_ASSERT(start < at);
    return start;
}

static bool lines_is_regional(bk_vim_text line, uint32_t at) {
    BK_ASSERT(at < line.size);
    return bk_grapheme_is_regional(bk_utf8_point(line.bytes + at));
}

uint32_t bk_vim_step_back(bk_vim_text line, uint32_t at) {
    BK_ASSERT(at <= line.size);
    if (at == line.size || !lines_is_regional(line, at)) return bk_vim_step_before(line, at);
    // From the start of a flag, the one before has two halves, if there is another one before it.
    uint32_t halves[3];
    uint32_t start = at;
    for (uint32_t half = 0; half < 3; half += 1) {
        if (start == 0) return bk_vim_step_before(line, at);
        start = lines_letter_start(line, start - 1U);
        if (!lines_is_regional(line, start)) return bk_vim_step_before(line, at);
        halves[half] = start;
    }
    BK_ASSERT(halves[1] < at);
    return halves[1];
}

uint32_t bk_vim_letter_in(bk_vim_text line, uint32_t at) {
    BK_ASSERT(at < line.size);
    const uint32_t point = bk_utf8_point(line.bytes + lines_letter_start(line, at));
    BK_ASSERT(point <= 0x10FFFFU);
    return point;
}

uint32_t bk_vim_blanks(bk_vim_text line) {
    BK_ASSERT(line.bytes != NULL || line.size == 0);
    uint32_t at = 0;
    while (bk_vim_is_blank_at(line, at)) at += 1;
    BK_ASSERT(at <= line.size);
    return at;
}

bool bk_vim_is_blank_at(bk_vim_text line, uint32_t at) {
    BK_ASSERT(line.bytes != NULL || line.size == 0);
    return at < line.size && (line.bytes[at] == ' ' || line.bytes[at] == '\t');
}

uint32_t bk_vim_letter_columns(
    bk_vim_text line, uint32_t at, uint32_t after, uint32_t column, uint32_t tab_size) {
    BK_ASSERT(at < after);
    BK_ASSERT(after <= line.size);
    BK_ASSERT(tab_size > 0);
    const uint8_t byte = line.bytes[at];
    if (byte == '\t') return tab_size - (column % tab_size);
    if (byte < 0x20U || byte == 0x7FU) return 2; // As `^A`.
    if (byte < 0x7FU) return 1;
    const uint32_t columns = blk_letter_columns(bk_vim_letter_in(line, at));
    return columns == 0 ? 1U : columns;
}

uint32_t bk_vim_text_columns(bk_vim_text text, uint32_t tab_size) {
    uint32_t columns = 0;
    uint32_t at = 0;
    BK_ASSERT(tab_size > 0);
    while (at < text.size) {
        const uint32_t after = bk_vim_step_after(text, at);
        columns += bk_vim_letter_columns(text, at, after, columns, tab_size);
        at = after;
    }
    BK_ASSERT(at == text.size);
    return columns;
}

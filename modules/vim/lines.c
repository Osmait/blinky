#define BLK_UNSTABLE
#include "vim/lines.h"

#include "base/assert.h"
#include "base/grapheme.h"
#include "base/utf8.h"

#include "blinky.h"
#include "vim/scratch.h"
#include "vim/structs.h"

#include <stdbool.h>
#include <stddef.h>
#include <stdint.h>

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

uint32_t bk_vim_size(const bk_vim_window *window) {
    const blk_place end = blk_text_end(lines_text(window));
    BK_ASSERT(end.byte < BK_VIM_NOWHERE);
    return (uint32_t)end.byte;
}

typedef struct lines_part {
    uint32_t start;
    uint32_t end;
} lines_part;

static lines_part lines_find(const bk_vim_window *window, uint32_t row) {
    uint64_t start = 0;
    uint64_t end = 0;
    const blk_result found = blk_text_line(lines_text(window), row, &start, &end);
    BK_ASSERT(found == BLK_OK);
    BK_ASSERT(start <= end);
    BK_ASSERT(end < BK_VIM_NOWHERE);
    return (lines_part){.start = (uint32_t)start, .end = (uint32_t)end};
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
    return bk_vim_copy(window, line.start, line.end);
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

bk_vim_place bk_vim_place_of(const bk_vim_window *window, uint32_t byte) {
    blk_place place = {0};
    const uint32_t size = bk_vim_size(window);
    uint32_t at = byte < size ? byte : size;
    // A place that was counted may be inside of a letter. Its start is at most three bytes before.
    while (blk_text_place(lines_text(window), at, &place) != BLK_OK) {
        BK_ASSERT(at > 0);
        at -= 1;
    }
    const uint32_t start = bk_vim_line_start(window, (uint32_t)place.line);
    BK_ASSERT(at >= start);
    return (bk_vim_place){.row = (uint32_t)place.line, .column = at - start};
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

static uint32_t lines_grapheme_start(bk_vim_text line, uint32_t at) {
    BK_ASSERT(at <= line.size);
    if (at == line.size) return at;
    const uint32_t letter = lines_letter_start(line, at);
    const uint32_t after = bk_vim_step_after(line, letter);
    const uint32_t start = bk_vim_step_before(line, after);
    BK_ASSERT(start <= letter);
    return start;
}

bk_vim_place bk_vim_on_letter(const bk_vim_window *window, bk_vim_place place) {
    const uint32_t last = bk_vim_row_last(window);
    const uint32_t row = place.row < last ? place.row : last;
    const bk_vim_text line = bk_vim_line(window, row);
    if (line.size == 0) return (bk_vim_place){.row = row};
    const uint32_t column = place.column >= line.size ? bk_vim_step_before(line, line.size)
                                                      : lines_grapheme_start(line, place.column);
    BK_ASSERT(row <= last);
    BK_ASSERT(column < line.size);
    return (bk_vim_place){.row = row, .column = column};
}

bk_vim_place bk_vim_in_line(const bk_vim_window *window, bk_vim_place place) {
    const uint32_t last = bk_vim_row_last(window);
    const uint32_t row = place.row < last ? place.row : last;
    const bk_vim_text line = bk_vim_line(window, row);
    BK_ASSERT(row <= last);
    if (place.column >= line.size) return (bk_vim_place){.row = row, .column = line.size};
    const uint32_t column = lines_grapheme_start(line, place.column);
    BK_ASSERT(column < line.size);
    return (bk_vim_place){.row = row, .column = column};
}

uint32_t bk_vim_byte_on_letter(const bk_vim_window *window, bk_vim_place place) {
    const bk_vim_place on = bk_vim_on_letter(window, place);
    BK_ASSERT(on.row <= place.row);
    return bk_vim_byte_of(window, on);
}

uint32_t bk_vim_letter_at(const bk_vim_window *window, bk_vim_place place) {
    const bk_vim_text line = bk_vim_line(window, place.row);
    if (place.column >= line.size) return BK_VIM_NOWHERE;
    const uint32_t letter = bk_vim_letter_in(line, place.column);
    BK_ASSERT(letter != BK_VIM_NOWHERE);
    return letter;
}

uint32_t bk_vim_first_letter(const bk_vim_window *window, uint32_t row) {
    const bk_vim_text line = bk_vim_line(window, row);
    const uint32_t blanks = bk_vim_blanks(line);
    BK_ASSERT(blanks <= line.size);
    return blanks;
}

uint32_t bk_vim_first_column(const bk_vim_window *window, uint32_t row) {
    const bk_vim_text line = bk_vim_line(window, row);
    const uint32_t blanks = bk_vim_blanks(line);
    BK_ASSERT(blanks <= line.size);
    return blanks == line.size ? bk_vim_step_before(line, line.size) : blanks;
}

uint32_t bk_vim_last_column(const bk_vim_window *window, uint32_t row) {
    const bk_vim_text line = bk_vim_line(window, row);
    const uint32_t last = bk_vim_step_before(line, line.size);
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
    const bk_vim_text line = bk_vim_line(window, row);
    const uint32_t at = bk_vim_byte_at_column(line, column, bk_vim_tab_size(window), past_end);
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

uint32_t bk_vim_columns_before(bk_vim_text line, uint32_t at, uint32_t tab_size) {
    BK_ASSERT(tab_size > 0);
    BK_ASSERT(line.bytes != NULL || line.size == 0);
    uint32_t columns = 0;
    uint32_t next = 0;
    while (next < at && next < line.size) {
        const uint32_t after = bk_vim_step_after(line, next);
        columns += bk_vim_letter_columns(line, next, after, columns, tab_size);
        next = after;
    }
    return at > line.size ? columns + (at - line.size) : columns;
}

uint32_t bk_vim_columns_of(bk_vim_text line, uint32_t tab_size) {
    const uint32_t columns = bk_vim_columns_before(line, line.size, tab_size);
    BK_ASSERT(line.size == 0 || columns > 0);
    return columns;
}

uint32_t bk_vim_byte_at_column(
    bk_vim_text line, uint32_t column, uint32_t tab_size, bool past_end) {
    BK_ASSERT(tab_size > 0);
    uint32_t columns = 0;
    uint32_t last = 0;
    uint32_t next = 0;
    while (next < line.size) {
        const uint32_t after = bk_vim_step_after(line, next);
        columns += bk_vim_letter_columns(line, next, after, columns, tab_size);
        if (columns > column) return next;
        last = next;
        next = after;
    }
    BK_ASSERT(last <= line.size);
    return past_end ? line.size : last;
}

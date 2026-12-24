// The indentation, and the commands that change some letters or lines where the cursor is.
#define BLK_UNSTABLE
#include "vim/operators.h"

#include "base/assert.h"
#include "base/utf8.h"

#include "blinky.h"
#include "vim/blocks.h"
#include "vim/edits.h"
#include "vim/insert.h"
#include "vim/kept.h"
#include "vim/letters.h"
#include "vim/lines.h"
#include "vim/scratch.h"
#include "vim/structs.h"

#include <stdbool.h>
#include <stddef.h>
#include <stdint.h>

uint32_t bk_vim_indent_columns(bk_vim_text line, uint32_t tab_size) {
    BK_ASSERT(tab_size > 0);
    const uint32_t blanks = bk_vim_blanks(line);
    BK_ASSERT(blanks <= line.size);
    uint32_t columns = 0;
    for (uint32_t at = 0; at < blanks; at += 1) {
        columns += line.bytes[at] == '\t' ? tab_size - (columns % tab_size) : 1U;
    }
    return columns;
}

void bk_vim_indent_write(const bk_vim_window *window, bk_vim_build *build, uint32_t columns) {
    const uint32_t tab_size = bk_vim_tab_size(window);
    BK_ASSERT(tab_size > 0);
    BK_ASSERT(build->scratch == &window->vim->scratch);
    const uint32_t tabs = window->buffer->options.expands_tab ? 0 : columns / tab_size;
    bk_vim_build_fill(build, '\t', tabs);
    bk_vim_build_fill(build, ' ', columns - (tabs * tab_size));
}

uint32_t bk_vim_shift_width(const bk_vim_window *window) {
    const uint32_t width = window->buffer->options.shift_width;
    const uint32_t tab_size = bk_vim_tab_size(window);
    BK_ASSERT(tab_size > 0);
    BK_ASSERT(width <= UINT16_MAX);
    return width == 0 ? tab_size : width;
}

static uint32_t shift_columns(
    const bk_vim_window *window, uint32_t columns, bool is_left, uint32_t amount) {
    const uint32_t width = bk_vim_shift_width(window);
    BK_ASSERT(amount > 0);
    BK_ASSERT(width > 0);
    uint64_t moved = columns;
    if (window->vim->options.shift_round) {
        const uint64_t rest = moved % width;
        const uint64_t less = amount - (rest > 0 && is_left ? 1U : 0U);
        moved -= rest;
        if (is_left) {
            moved = moved > less * width ? moved - (less * width) : 0;
        } else {
            moved += (uint64_t)amount * width;
        }
    } else {
        const uint64_t total = (uint64_t)amount * width;
        moved = is_left ? (moved > total ? moved - total : 0) : moved + total;
    }
    return moved > UINT16_MAX ? UINT16_MAX : (uint32_t)moved;
}

bool bk_vim_shift(
    bk_vim_window *window, uint32_t first, uint32_t last, bool is_left, uint32_t amount) {
    BK_ASSERT(first <= last);
    BK_ASSERT(last <= bk_vim_row_last(window));
    window->change_mark = bk_vim_line_start(window, first);
    bk_vim_edits edits = bk_vim_edits_open(window);
    for (uint32_t row = first; row <= last; row += 1) {
        const bk_vim_text line = bk_vim_line(window, row);
        if (line.size == 0) continue;
        const uint32_t columns = bk_vim_indent_columns(line, bk_vim_tab_size(window));
        bk_vim_build indent = bk_vim_build_open(&window->vim->scratch);
        bk_vim_indent_write(window, &indent, shift_columns(window, columns, is_left, amount));
        const uint32_t blanks = bk_vim_blanks(line);
        const bk_vim_text text = bk_vim_build_text(&indent);
        if (bk_vim_text_is(text, bk_vim_text_part(line, 0, blanks))) continue;
        const uint32_t start = bk_vim_line_start(window, row);
        bk_vim_edits_add(&edits, start, start + blanks, text);
    }
    if (edits.count == 0) {
        // Vim saves the lines before it knows that nothing moves: there is a step of undo.
        const bk_vim_text line = bk_vim_line(window, first);
        const bk_vim_text letter = bk_vim_text_keep(
            &window->vim->scratch, bk_vim_text_part(line, 0, bk_vim_step_after(line, 0)));
        const uint32_t start = bk_vim_line_start(window, first);
        if (letter.size > 0) bk_vim_edits_add(&edits, start, start + letter.size, letter);
    }
    return bk_vim_edits_apply(window, &edits);
}

bool bk_vim_shift_block(
    bk_vim_window *window, const bk_vim_region *region, bool is_left, uint32_t amount) {
    uint32_t left = 0;
    uint32_t right = 0;
    bk_vim_region_columns(window, region, &left, &right);
    BK_ASSERT(amount > 0);
    bk_vim_edits edits = bk_vim_edits_open(window);
    const uint64_t columns = (uint64_t)amount * bk_vim_shift_width(window);
    const bk_vim_block_shift shift = {
        .columns = columns > UINT16_MAX ? UINT16_MAX : (uint32_t)columns,
        .is_left = is_left,
        .expands_tab = window->buffer->options.expands_tab};
    for (uint32_t row = region->start.row; row <= region->end.row; row += 1) {
        const bk_vim_text line = bk_vim_line(window, row);
        if (line.size == 0) continue;
        bk_vim_block block = bk_vim_region_block(window, left, right);
        bk_vim_build build = bk_vim_build_open(&window->vim->scratch);
        if (!bk_vim_block_move(&build, line, &block, &shift)) continue;
        const uint32_t start = bk_vim_line_start(window, row);
        bk_vim_edits_add(&edits, start, start + line.size, bk_vim_build_text(&build));
    }
    BK_ASSERT(edits.count <= region->end.row - region->start.row + 1U);
    return bk_vim_edits_apply(window, &edits);
}

bool bk_vim_tilde(bk_vim_window *window, uint32_t count) {
    BK_ASSERT(count > 0);
    const bk_vim_place at = bk_vim_place_of(window, window->cursor);
    const bk_vim_text line = bk_vim_line(window, at.row);
    if (line.size == 0) return false;
    uint32_t end = at.column;
    for (uint32_t left = count; left > 0 && end < line.size; left -= 1) {
        end = bk_vim_step_after(line, end);
    }
    bk_vim_build build = bk_vim_build_open(&window->vim->scratch);
    for (uint32_t next = at.column; next < end;) {
        const uint32_t point = bk_vim_letter_in(line, next);
        bk_vim_build_letter(&build, bk_vim_other_case(point));
        next += bk_utf8_point_bytes(point);
    }
    const uint32_t start = bk_vim_line_start(window, at.row);
    const bk_vim_text text = bk_vim_build_text(&build);
    bk_vim_change_begin(window);
    const bool is_done = bk_vim_change(window, start + at.column, start + end, text);
    if (is_done) {
        const uint32_t after = at.column + text.size;
        window->cursor = bk_vim_byte_on_letter(
            window, (bk_vim_place){.row = at.row, .column = after});
        window->wants_again = true;
        bk_vim_change_marks(window, start + at.column, start + after);
    }
    bk_vim_change_end(window);
    BK_ASSERT(window->cursor <= bk_vim_size(window));
    return is_done;
}

/// `r` with Enter: the letters become one line break, with the indentation of `'autoindent'`.
static bool shift_replace_with_line(
    bk_vim_window *window, bk_vim_place at, uint32_t end, bk_vim_text line) {
    const bool indents = window->buffer->options.indents;
    bk_vim_text indent = {0};
    if (indents) indent = bk_vim_insert_indent(window, line, at.column);
    uint32_t after = end;
    while (indents && bk_vim_is_blank_at(line, after)) after += 1;
    // An indentation with nothing after it goes away with the insert.
    if (after >= line.size) indent = (bk_vim_text){0};
    BK_ASSERT(at.column <= after);
    bk_vim_build build = bk_vim_build_open(&window->vim->scratch);
    bk_vim_build_fill(&build, '\n', 1);
    bk_vim_build_add(&build, indent);
    const uint32_t start = bk_vim_line_start(window, at.row);
    if (!bk_vim_change(window, start + at.column, start + after, bk_vim_build_text(&build))) {
        return false;
    }
    const uint32_t column = indent.size > 0 ? indent.size - 1U : 0;
    window->cursor = bk_vim_byte_on_letter(
        window, (bk_vim_place){.row = at.row + 1U, .column = column});
    window->wants_again = true;
    BK_ASSERT(window->cursor <= bk_vim_size(window));
    return true;
}

/// `".` gets the letter, with CTRL-V before one of control.
static bool shift_keep_letter(bk_vim_window *window, uint32_t letter) {
    BK_ASSERT(letter <= 0x10FFFFU);
    bk_vim_build build = bk_vim_build_open(&window->vim->scratch);
    if ((letter < ' ' && letter != '\n') || letter == 0x7FU) bk_vim_build_fill(&build, 0x16U, 1);
    bk_vim_build_letter(&build, letter);
    const bool is_kept = bk_vim_kept_set(&window->vim->insert_last, bk_vim_build_text(&build));
    BK_ASSERT(is_kept);
    return is_kept;
}

bool bk_vim_replace_letters(bk_vim_window *window, uint32_t letter, uint32_t count) {
    BK_ASSERT(count > 0);
    const bk_vim_place at = bk_vim_place_of(window, window->cursor);
    const bk_vim_text line = bk_vim_line(window, at.row);
    uint32_t end = at.column;
    for (uint32_t left = count; left > 0; left -= 1) {
        if (end >= line.size) return false;
        end = bk_vim_step_after(line, end);
    }
    if (!shift_keep_letter(window, letter)) return false;
    bk_vim_change_begin(window);
    bool is_done = false;
    if (letter == '\n') {
        is_done = shift_replace_with_line(window, at, end, line);
    } else {
        bk_vim_build build = bk_vim_build_open(&window->vim->scratch);
        for (uint32_t index = 0; index < count; index += 1) bk_vim_build_letter(&build, letter);
        const bk_vim_text text = bk_vim_build_text(&build);
        const uint32_t start = bk_vim_line_start(window, at.row);
        is_done = bk_vim_change(window, start + at.column, start + end, text);
        if (is_done) {
            window->cursor = start + at.column + text.size - bk_utf8_point_bytes(letter);
            window->wants_again = true;
            bk_vim_change_marks(window, start + at.column, window->cursor);
        }
    }
    bk_vim_change_end(window);
    BK_ASSERT(window->cursor <= bk_vim_size(window));
    return is_done;
}

/// One letter for each letter of some lines, but for their ends.
static void shift_fill(
    bk_vim_window *window, const bk_vim_region *region, uint32_t letter, bk_vim_edits *edits) {
    BK_ASSERT(region->kind != BK_VIM_BLOCK);
    const bool is_chars = region->kind == BK_VIM_CHARS;
    for (uint32_t row = region->start.row; row <= region->end.row; row += 1) {
        const bk_vim_text line = bk_vim_line(window, row);
        const uint32_t from = is_chars && row == region->start.row ? region->start.column : 0;
        uint32_t to = line.size;
        if (is_chars && row == region->end.row) {
            to = region->is_inclusive ? bk_vim_step_after(line, region->end.column)
                                      : region->end.column;
        }
        if (to <= from) continue;
        bk_vim_build build = bk_vim_build_open(&window->vim->scratch);
        for (uint32_t at = from; at < to; at = bk_vim_step_after(line, at)) {
            bk_vim_build_letter(&build, letter);
        }
        const uint32_t start = bk_vim_line_start(window, row);
        BK_ASSERT(to <= line.size);
        bk_vim_edits_add(edits, start + from, start + to, bk_vim_build_text(&build));
    }
}

static void shift_fill_block(
    bk_vim_window *window, const bk_vim_region *region, uint32_t letter, bk_vim_edits *edits) {
    uint32_t left = 0;
    uint32_t right = 0;
    bk_vim_region_columns(window, region, &left, &right);
    uint32_t columns = letter < 0x80U ? 1U : blk_letter_columns(letter);
    if (columns == 0) columns = 1;
    BK_ASSERT(columns <= 2);
    for (uint32_t row = region->start.row; row <= region->end.row; row += 1) {
        const bk_vim_text line = bk_vim_line(window, row);
        bk_vim_block block = bk_vim_region_block(window, left, right);
        bk_vim_block_find(&block, line, BK_VIM_BLOCK_REPLACE);
        bk_vim_build build = bk_vim_build_open(&window->vim->scratch);
        if (!bk_vim_block_replace(&build, line, &block, letter, columns)) continue;
        const uint32_t start = bk_vim_line_start(window, row);
        BK_ASSERT(block.bytes > 0);
        bk_vim_edits_add(edits, start, start + line.size, bk_vim_build_text(&build));
    }
}

bool bk_vim_replace_region(bk_vim_window *window, const bk_vim_region *region, uint32_t letter) {
    const uint32_t own = letter == '\n' ? '\r' : letter;
    BK_ASSERT(region->start.row <= region->end.row);
    bk_vim_edits edits = bk_vim_edits_open(window);
    bk_vim_place cursor = region->start;
    if (region->kind == BK_VIM_BLOCK) {
        shift_fill_block(window, region, own, &edits);
        cursor.column = bk_vim_column_byte(window, cursor.row, region->left, true);
    } else {
        shift_fill(window, region, own, &edits);
        if (region->kind == BK_VIM_LINES) cursor.column = 0;
    }
    window->cursor = bk_vim_byte_on_letter(window, cursor);
    window->wants_again = true;
    BK_ASSERT(window->cursor <= bk_vim_size(window));
    return bk_vim_edits_apply(window, &edits);
}

/// The last two letters of what a line adds to the ones before.
typedef struct shift_ending {
    uint32_t last;
    uint32_t before;
} shift_ending;

static shift_ending shift_ending_of(bk_vim_text line, uint32_t from) {
    BK_ASSERT(from <= line.size);
    shift_ending ending = {0};
    if (from == line.size) return ending;
    const uint32_t last = bk_vim_step_before(line, line.size);
    ending.last = bk_vim_letter_in(line, last);
    if (last > from) ending.before = bk_vim_letter_in(line, bk_vim_step_before(line, last));
    BK_ASSERT(ending.last != BK_VIM_NOWHERE);
    return ending;
}

/// How many spaces go between two lines that are joined.
static uint32_t shift_spaces(const bk_vim_window *window, shift_ending ending, bk_vim_text next) {
    BK_ASSERT(window->vim != NULL);
    BK_ASSERT(!bk_vim_is_blank_at(next, 0));
    if (next.size == 0 || next.bytes[0] == ')' || ending.last == '\t') return 0;
    const bool has_space = ending.last == ' ';
    const uint32_t end = has_space ? ending.before : ending.last;
    const bool is_sentence = end == '.' || end == '?' || end == '!';
    return (has_space ? 0U : 1U) + (window->vim->options.joins_spaces && is_sentence ? 1U : 0U);
}

bool bk_vim_join(bk_vim_window *window, uint32_t row, uint32_t count, bool adds_spaces) {
    const uint32_t last = bk_vim_row_last(window);
    BK_ASSERT(count >= 2);
    BK_ASSERT(row <= last);
    if (count - 1U > last - row && count <= 2) return false;
    const uint32_t joined = count - 1U > last - row ? last - row : count - 1U;
    bk_vim_edits edits = bk_vim_edits_open(window);
    bk_vim_text line = bk_vim_line(window, row);
    uint32_t size = line.size;
    uint32_t column = 0;
    shift_ending ending = adds_spaces ? shift_ending_of(line, 0) : (shift_ending){0};
    for (uint32_t index = 1; index <= joined; index += 1) {
        const uint32_t start = bk_vim_line_start(window, row + index);
        line = bk_vim_line(window, row + index);
        const uint32_t skipped = adds_spaces ? bk_vim_blanks(line) : 0;
        const bk_vim_text rest = bk_vim_text_part(line, skipped, line.size);
        const uint32_t spaces = adds_spaces && size > 0 ? shift_spaces(window, ending, rest) : 0;
        bk_vim_build build = bk_vim_build_open(&window->vim->scratch);
        bk_vim_build_fill(&build, ' ', spaces);
        bk_vim_edits_add(&edits, start - 1U, start + skipped, bk_vim_build_text(&build));
        column = size;
        size += spaces + rest.size;
        ending = adds_spaces ? shift_ending_of(line, skipped) : (shift_ending){0};
    }
    bk_vim_change_begin(window);
    const bool is_done = bk_vim_edits_apply(window, &edits);
    if (is_done) {
        const uint32_t start = bk_vim_line_start(window, row);
        window->cursor = bk_vim_byte_on_letter(
            window, (bk_vim_place){.row = row, .column = column});
        window->wants_again = true;
        bk_vim_change_marks(window, start, start + column);
    }
    bk_vim_change_end(window);
    return is_done;
}

// The indentation, and the commands that change some letters or lines where the cursor is.
#define BLK_UNSTABLE
#include "vim/operators.h"

#include "base/assert.h"
#include "base/utf8.h"

#include "blinky.h"
#include "vim/blocks.h"
#include "vim/changes.h"
#include "vim/comments.h"
#include "vim/edits.h"
#include "vim/events.h"
#include "vim/ex_parts.h"
#include "vim/insert.h"
#include "vim/kept.h"
#include "vim/key.h"
#include "vim/letters.h"
#include "vim/lines.h"
#include "vim/near.h"
#include "vim/notation.h"
#include "vim/pending.h"
#include "vim/scratch.h"
#include "vim/structs.h"
#include "vim/typeahead.h"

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

/// Whether a line starts with a text, which is as long as its blanks.
static bool shift_is_there(bk_vim_near *line, uint32_t blanks, bk_vim_text text) {
    BK_ASSERT(blanks <= line->size);
    if (text.size != blanks) return false;
    uint32_t same = 0;
    while (same < blanks && bk_vim_near_byte(line, same) == text.bytes[same]) same += 1;
    BK_ASSERT(same <= blanks);
    return same == blanks;
}

void bk_vim_shift_say(bk_vim_window *window, uint32_t lines, bool is_left, uint32_t amount) {
    BK_ASSERT(lines > 0);
    BK_ASSERT(amount > 0);
    if (lines <= window->vim->options.report) return;
    bk_vim_build build = bk_vim_build_open(&window->vim->scratch);
    bk_vim_build_add(&build, is_left ? BK_VIM_TEXT("<ed ") : BK_VIM_TEXT(">ed "));
    bk_vim_build_number(&build, amount, 10);
    bk_vim_build_add(&build, amount == 1 ? BK_VIM_TEXT(" time") : BK_VIM_TEXT(" times"));
    bk_vim_say_lines(window, (bk_vim_text){0}, lines, bk_vim_build_text(&build));
}

bool bk_vim_shift(
    bk_vim_window *window, uint32_t first, uint32_t last, bool is_left, uint32_t amount) {
    BK_ASSERT(first <= last);
    BK_ASSERT(last <= bk_vim_row_last(window));
    bk_vim_change_begin(window); // `:>` has none yet.
    bk_vim_change_at(window, bk_vim_line_start(window, first));
    bk_vim_change_around(window, first, last);
    bk_vim_edits edits = bk_vim_edits_open_rows(window, first, last);
    for (uint32_t row = first; row <= last; row += 1) {
        bk_vim_near line = bk_vim_near_open(window, row);
        if (line.size == 0) continue;
        const uint32_t columns = bk_vim_indent_in(window, row);
        bk_vim_build indent = bk_vim_build_open(&window->vim->scratch);
        bk_vim_indent_write(window, &indent, shift_columns(window, columns, is_left, amount));
        const uint32_t blanks = bk_vim_near_blanks(&line);
        const bk_vim_text text = bk_vim_build_text(&indent);
        if (shift_is_there(&line, blanks, text)) continue;
        bk_vim_edits_add(&edits, line.start, line.start + blanks, text);
    }
    if (edits.count == 0) {
        // Vim saves the lines before it knows that nothing moves: there is a step of undo.
        const uint32_t start = bk_vim_line_start(window, first);
        const uint32_t end = start + bk_vim_letter_after(window, (bk_vim_place){.row = first});
        const bk_vim_text letter = bk_vim_copy(window, start, end);
        if (letter.size > 0) bk_vim_edits_add(&edits, start, start + letter.size, letter);
    }
    const bool is_done = bk_vim_edits_apply(window, &edits);
    bk_vim_change_end(window);
    return is_done;
}

bool bk_vim_shift_block(
    bk_vim_window *window, const bk_vim_region *region, bool is_left, uint32_t amount) {
    uint32_t left = 0;
    uint32_t right = 0;
    bk_vim_region_columns(window, region, &left, &right);
    BK_ASSERT(amount > 0);
    bk_vim_edits edits = bk_vim_edits_open_rows(window, region->start.row, region->end.row);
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
    bk_vim_change_at(window, bk_vim_line_start(window, region->start.row));
    bk_vim_change_around(window, region->start.row, region->end.row);
    return bk_vim_edits_apply(window, &edits);
}

/// The letters that `~` changes, from a place on, go to `build`. The place that comes back is the
/// one after them: with `~` in `'whichwrap'` a line goes on in the next one.
static bk_vim_place shift_tilde_letters(
    bk_vim_window *window, bk_vim_place at, uint32_t count, bk_vim_build *build) {
    const bool wraps = (window->vim->options.wraps & BK_VIM_WRAP_TILDE) != 0;
    const uint32_t last = bk_vim_row_last(window);
    BK_ASSERT(count > 0);
    BK_ASSERT(at.row <= last);
    for (uint32_t left = count; left > 0;) {
        bk_vim_near line = bk_vim_near_open(window, at.row);
        const uint32_t before = left;
        while (left > 0 && at.column < line.size) {
            const uint32_t end = bk_vim_near_after(&line, at.column);
            while (at.column < end) {
                const uint32_t point = bk_vim_near_letter(&line, at.column);
                const bool is_mark = point == BK_VIM_MARK_IOTA;
                bk_vim_build_letter(build, is_mark ? point : bk_vim_other_case(point));
                at.column += bk_utf8_point_bytes(point);
            }
            left -= 1;
        }
        if (at.column < line.size || !wraps || at.row == last) break;
        if (left == before) left -= 1; // An empty line is one of them.
        bk_vim_build_letter(build, '\n');
        at = (bk_vim_place){.row = at.row + 1U};
    }
    return at;
}

bool bk_vim_tilde(bk_vim_window *window, uint32_t count) {
    BK_ASSERT(count > 0);
    const uint32_t start = window->cursor;
    const bk_vim_place at = bk_vim_place_of(window, start);
    const bool wraps = (window->vim->options.wraps & BK_VIM_WRAP_TILDE) != 0;
    if (bk_vim_line_size(window, at.row) == 0 && !wraps) return false;
    bk_vim_build build = bk_vim_build_open(&window->vim->scratch);
    const bk_vim_place end = shift_tilde_letters(window, at, count, &build);
    const bk_vim_text text = bk_vim_build_text(&build);
    const uint32_t after = bk_vim_byte_of(window, end);
    bk_vim_edits edits = bk_vim_edits_open(window);
    edits.are_same = bk_vim_text_is(text, bk_vim_copy(window, start, after));
    bk_vim_edits_add(&edits, start, after, text);
    bk_vim_change_begin(window);
    bk_vim_change_at(window, start);
    const bool is_done = bk_vim_edits_apply(window, &edits);
    if (is_done) {
        window->cursor = bk_vim_byte_on_letter(window, bk_vim_place_of(window, start + text.size));
        window->wants_again = true;
        bk_vim_insert_goes_on(window, start + text.size);
        // The end is the letter before the cursor, as `n_swapchar` leaves it.
        const bk_vim_place now = bk_vim_place_of(window, window->cursor);
        const uint32_t before = now.column > 0 ? bk_vim_letter_before(window, now) : 0U;
        bk_vim_mark *marks = window->buffer->specials;
        // Not `bk_vim_change_marks`: at the end of a line it ends before it starts.
        bk_vim_mark_set(window, &marks[BK_VIM_MARK_START], start);
        bk_vim_mark_set(
            window, &marks[BK_VIM_MARK_END], bk_vim_line_start(window, now.row) + before);
    }
    bk_vim_change_end(window);
    BK_ASSERT(window->cursor <= bk_vim_size(window));
    return is_done;
}

/// `r` with Enter: the letters become one line break, with the indentation of `'autoindent'`.
static bool shift_replace_with_line(bk_vim_window *window, bk_vim_place at, uint32_t end) {
    bk_vim_near line = bk_vim_near_open(window, at.row);
    const bool indents = window->buffer->options.indents;
    bk_vim_text indent = {0};
    if (indents) indent = bk_vim_insert_indent(window, at);
    uint32_t after = end;
    while (indents && bk_vim_near_is_blank(&line, after)) after += 1;
    // An indentation with nothing after it goes away with the insert.
    if (after >= line.size) indent = (bk_vim_text){0};
    BK_ASSERT(at.column <= after);
    bk_vim_build build = bk_vim_build_open(&window->vim->scratch);
    bk_vim_build_fill(&build, '\n', 1);
    bk_vim_build_add(&build, indent);
    const uint32_t start = bk_vim_line_start(window, at.row);
    bk_vim_change_at(window, start + at.column);
    if (!bk_vim_change(window, start + at.column, start + after, bk_vim_build_text(&build))) {
        return false;
    }
    const uint32_t column = indent.size > 0 ? indent.size - 1U : 0;
    window->cursor = bk_vim_byte_on_letter(
        window, (bk_vim_place){.row = at.row + 1U, .column = column});
    window->wants_again = true;
    // As an insert: from the letter to where the next one would go.
    bk_vim_change_marks(window, start + at.column, start + at.column + build.size);
    BK_ASSERT(window->cursor <= bk_vim_size(window));
    return true;
}

/// `".` gets the letter, with CTRL-V before one of control.
static bool shift_keep_letter(bk_vim_window *window, const bk_vim_letter *letter) {
    const uint32_t point = letter->point;
    BK_ASSERT(letter->size > 0);
    bk_vim_build build = bk_vim_build_open(&window->vim->scratch);
    if ((point < ' ' && point != '\n') || point == 0x7FU) bk_vim_build_fill(&build, 0x16U, 1);
    bk_vim_build_add(&build, (bk_vim_text){.bytes = letter->bytes, .size = letter->size});
    window->vim->has_insert_last = true;
    window->vim->lost_insert_last = false;
    const bool is_kept = bk_vim_kept_set(&window->vim->insert_last, bk_vim_build_text(&build));
    BK_ASSERT(is_kept);
    return is_kept;
}

/// What `r` writes for a letter. No text has a carriage return: it is a line break, as in an
/// insert.
static bk_vim_text shift_letter(const bk_vim_letter *letter) {
    BK_ASSERT(letter->size > 0);
    BK_ASSERT(letter->size <= BK_VIM_LETTER_BYTES);
    if (letter->point == '\r') return BK_VIM_TEXT("\n");
    return (bk_vim_text){.bytes = letter->bytes, .size = letter->size};
}

/// Where some letters from the cursor on end. False if the line has not so many.
static bool shift_letters_end(const bk_vim_window *window, uint32_t count, uint32_t *end) {
    const bk_vim_place at = bk_vim_place_of(window, window->cursor);
    bk_vim_near line = bk_vim_near_open(window, at.row);
    BK_ASSERT(count > 0);
    *end = at.column;
    for (uint32_t left = count; left > 0; left -= 1) {
        if (*end >= line.size) return false;
        *end = bk_vim_near_after(&line, *end);
    }
    BK_ASSERT(*end <= line.size);
    return true;
}

bool bk_vim_replace_has_tabs(const bk_vim_window *window) {
    BK_ASSERT(window->buffer != NULL);
    BK_ASSERT(window->vim != NULL);
    return window->buffer->options.expands_tab || window->vim->options.smart_tab;
}

bool bk_vim_replace_with_tabs(bk_vim_window *window, uint32_t count) {
    struct blk_vim *vim = window->vim;
    uint32_t end = 0;
    BK_ASSERT(window->mode == BK_VIM_NORMAL);
    if (!shift_letters_end(window, count, &end)) return false;
    BK_ASSERT(end > 0);
    bk_vim_build build = bk_vim_build_open(&vim->scratch);
    bk_vim_build_number(&build, count, 10);
    const bk_vim_text digits = bk_vim_build_text(&build);
    bk_vim_keys keys = bk_vim_keys_open(&vim->scratch);
    for (uint32_t at = 0; at < digits.size; at += 1) bk_vim_keys_add(&keys, digits.bytes[at]);
    bk_vim_keys_add(&keys, 'R');
    bk_vim_keys_add(&keys, BK_VIM_KEY_TAB);
    bk_vim_keys_add(&keys, BK_VIM_KEY_ESCAPE);
    if (vim->scratch.is_full) return false;
    // After CTRL-O these are all of one command.
    if (window->insert.one_command != 0) window->insert.one_command_keys = vim->typeahead.count;
    return bk_vim_stuff(vim, keys.all, keys.count, false);
}

bool bk_vim_replace_letters(bk_vim_window *window, const bk_vim_letter *letter, uint32_t count) {
    BK_ASSERT(count > 0);
    const bk_vim_place at = bk_vim_place_of(window, window->cursor);
    uint32_t end = 0;
    if (!shift_letters_end(window, count, &end)) return false;
    if (!shift_keep_letter(window, letter)) return false;
    bk_vim_change_begin(window);
    bool is_done = false;
    if (letter->point == '\n') {
        is_done = shift_replace_with_line(window, at, end);
    } else {
        bk_vim_build build = bk_vim_build_open(&window->vim->scratch);
        const bk_vim_text own = shift_letter(letter);
        for (uint32_t index = 0; index < count; index += 1) bk_vim_build_add(&build, own);
        const bk_vim_text text = bk_vim_build_text(&build);
        const uint32_t start = bk_vim_line_start(window, at.row);
        is_done = bk_vim_change(window, start + at.column, start + end, text);
        if (is_done) {
            const uint32_t last = start + at.column + text.size - own.size;
            window->cursor = bk_vim_byte_on_letter(window, bk_vim_place_of(window, last));
            window->wants_again = true;
            bk_vim_change_marks(window, start + at.column, last);
        }
    }
    bk_vim_change_end(window);
    BK_ASSERT(window->cursor <= bk_vim_size(window));
    return is_done;
}

/// One letter for each letter of some lines, but for their ends.
static void shift_fill(
    bk_vim_window *window, const bk_vim_region *region, bk_vim_text letter, bk_vim_edits *edits) {
    BK_ASSERT(region->kind != BK_VIM_BLOCK);
    const bool is_chars = region->kind == BK_VIM_CHARS;
    for (uint32_t row = region->start.row; row <= region->end.row; row += 1) {
        bk_vim_near line = bk_vim_near_open(window, row);
        const uint32_t from = is_chars && row == region->start.row ? region->start.column : 0;
        uint32_t to = line.size;
        if (is_chars && row == region->end.row) {
            to = region->is_inclusive ? bk_vim_near_after(&line, region->end.column)
                                      : region->end.column;
        }
        if (to <= from) continue;
        bk_vim_build build = bk_vim_build_open(&window->vim->scratch);
        for (uint32_t at = from; at < to; at = bk_vim_near_after(&line, at)) {
            bk_vim_build_add(&build, letter);
        }
        const uint32_t start = bk_vim_line_start(window, row);
        BK_ASSERT(to <= line.size);
        bk_vim_edits_add(edits, start + from, start + to, bk_vim_build_text(&build));
    }
}

static void shift_fill_block(
    bk_vim_window *window, const bk_vim_region *region, bk_vim_text letter, bk_vim_edits *edits) {
    uint32_t left = 0;
    uint32_t right = 0;
    bk_vim_region_columns(window, region, &left, &right);
    const uint32_t point = bk_utf8_point(letter.bytes);
    uint32_t columns = point < 0x80U ? 1U : blk_letter_columns(point);
    if (columns == 0) columns = 1;
    BK_ASSERT(columns <= 2);
    for (uint32_t row = region->start.row; row <= region->end.row; row += 1) {
        const bk_vim_text line = bk_vim_line(window, row);
        bk_vim_block block = bk_vim_region_block(window, left, right);
        bk_vim_block_find(&block, line, BK_VIM_BLOCK_REPLACE);
        bk_vim_build build = bk_vim_build_open(&window->vim->scratch);
        if (!bk_vim_block_replace(&build, line, &block, letter, columns)) continue;
        const uint32_t start = bk_vim_line_start(window, row) + block.start;
        BK_ASSERT(block.bytes > 0);
        bk_vim_edits_add(edits, start, start + block.bytes, bk_vim_build_text(&build));
    }
}

/// `[ and `] after `r`: where the area started, and its last letter. In a block both stay in their
/// columns.
static void shift_fill_marks(const bk_vim_window *window, const bk_vim_edits *edits,
    bk_vim_place start, bk_vim_place end, uint32_t letter_bytes) {
    const uint32_t from = bk_vim_byte_of(window, bk_vim_in_line(window, start));
    uint32_t to = bk_vim_byte_of(window, bk_vim_in_line(window, end));
    BK_ASSERT(start.row <= end.row);
    BK_ASSERT(letter_bytes > 0);
    if (edits != NULL && edits->count > 0) {
        const blk_edit *last = &edits->all[edits->count - 1U];
        const uint32_t after = bk_vim_edits_move(edits, (uint32_t)last->start, false) +
                               (uint32_t)last->text_bytes;
        // An empty last line has no edit, and then it is where the line is.
        if (after > to || bk_vim_place_of(window, after).row == end.row) to = after - letter_bytes;
    }
    bk_vim_change_marks(window, from < to ? from : to, to);
}

bool bk_vim_replace_region(
    bk_vim_window *window, const bk_vim_region *region, const bk_vim_letter *letter) {
    const bk_vim_text own = shift_letter(letter);
    const bool is_block = region->kind == BK_VIM_BLOCK;
    BK_ASSERT(region->start.row <= region->end.row);
    bk_vim_edits edits = bk_vim_edits_open_rows(window, region->start.row, region->end.row);
    bk_vim_place cursor = region->start;
    bk_vim_place end = region->end;
    if (is_block) {
        shift_fill_block(window, region, own, &edits);
        cursor.column = bk_vim_column_byte(window, cursor.row, region->left, true);
        end.column = bk_vim_column_byte(window, end.row, region->right, true);
        const uint32_t after = bk_vim_letter_after(window, end); // Its last byte, as in Vim.
        if (after > end.column) end.column = after - 1U;
    } else {
        shift_fill(window, region, own, &edits);
        if (region->kind == BK_VIM_LINES) cursor.column = 0;
    }
    window->cursor = bk_vim_byte_on_letter(window, cursor);
    window->wants_again = true;
    BK_ASSERT(window->cursor <= bk_vim_size(window));
    if (!bk_vim_edits_apply(window, &edits)) return false;
    if (own.bytes[0] != '\n') { // Each letter has another one in its place.
        shift_fill_marks(window, is_block ? NULL : &edits, cursor, end, own.size);
    }
    // A line that was cut may end before the cursor.
    window->cursor = bk_vim_byte_on_letter(window, bk_vim_place_of(window, window->cursor));
    return true;
}

/// The last two letters of what a line adds to the ones before.
typedef struct shift_ending {
    uint32_t last;
    uint32_t before;
} shift_ending;

static shift_ending shift_ending_of(const bk_vim_window *window, uint32_t row, uint32_t from) {
    bk_vim_near line = bk_vim_near_open(window, row);
    BK_ASSERT(from <= line.size);
    shift_ending ending = {0};
    if (from == line.size) return ending;
    const uint32_t last = bk_vim_near_before(&line, line.size);
    ending.last = bk_vim_near_letter(&line, last);
    if (last > from) ending.before = bk_vim_near_letter(&line, bk_vim_near_before(&line, last));
    BK_ASSERT(ending.last != BK_VIM_NOWHERE);
    return ending;
}

/// How many spaces go between two lines that are joined. `next` is the first letter of the second
/// one, or BK_VIM_NOWHERE.
static uint32_t shift_spaces(const bk_vim_window *window, shift_ending ending, uint32_t next) {
    BK_ASSERT(window->vim != NULL);
    BK_ASSERT(next != ' ');
    BK_ASSERT(next != '\t');
    if (next == BK_VIM_NOWHERE || next == ')' || ending.last == '\t') return 0;
    const bool has_space = ending.last == ' ';
    const uint32_t end = has_space ? ending.before : ending.last;
    const bool is_sentence = end == '.' || end == '?' || end == '!';
    return (has_space ? 0U : 1U) + (window->vim->options.joins_spaces && is_sentence ? 1U : 0U);
}

uint32_t bk_vim_join_spaces(
    const bk_vim_window *window, uint32_t row, uint32_t from, uint32_t next) {
    BK_ASSERT(row <= bk_vim_row_last(window));
    BK_ASSERT(from <= bk_vim_line_size(window, row));
    return shift_spaces(window, shift_ending_of(window, row, from), next);
}

/// What a line has before this goes away when it is joined with the one before.
static uint32_t shift_join_start(const bk_vim_window *window, uint32_t row, bool adds_spaces) {
    const uint32_t comment = bk_vim_comment_joined(window, row);
    if (!adds_spaces) return comment;
    if (comment == 0) return bk_vim_first_letter(window, row);
    bk_vim_near line = bk_vim_near_open(window, row);
    uint32_t start = comment;
    BK_ASSERT(start <= line.size);
    while (start < line.size && bk_vim_near_is_blank(&line, start)) start += 1;
    BK_ASSERT(start >= comment);
    return start;
}

bool bk_vim_join(bk_vim_window *window, uint32_t row, uint32_t count, bool adds_spaces) {
    const uint32_t last = bk_vim_ex_keeps_end(window) ? bk_vim_ex_row_last(window, row)
                                                      : bk_vim_row_last(window);
    BK_ASSERT(count >= 2);
    BK_ASSERT(row <= last);
    if (count - 1U > last - row && count <= 2) return false;
    const uint32_t joined = count - 1U > last - row ? last - row : count - 1U;
    bk_vim_edits edits = bk_vim_edits_open(window);
    edits.are_joins = true;
    const uint32_t first_size = bk_vim_line_size(window, row);
    uint32_t size = first_size;
    uint32_t column = 0;
    shift_ending ending = adds_spaces ? shift_ending_of(window, row, 0) : (shift_ending){0};
    for (uint32_t index = 1; index <= joined; index += 1) {
        const uint32_t start = bk_vim_line_start(window, row + index);
        const uint32_t skipped = shift_join_start(window, row + index, adds_spaces);
        const bk_vim_place first = {.row = row + index, .column = skipped};
        const uint32_t spaces = adds_spaces && size > 0
                                    ? shift_spaces(window, ending, bk_vim_letter_at(window, first))
                                    : 0;
        bk_vim_build build = bk_vim_build_open(&window->vim->scratch);
        bk_vim_build_fill(&build, ' ', spaces);
        bk_vim_edits_add(&edits, start - 1U, start + skipped, bk_vim_build_text(&build));
        column = size;
        size += spaces + bk_vim_line_size(window, row + index) - skipped;
        ending = adds_spaces ? shift_ending_of(window, row + index, skipped) : (shift_ending){0};
    }
    bk_vim_change_begin(window);
    const bool is_done = bk_vim_edits_apply(window, &edits);
    if (is_done) {
        const uint32_t start = bk_vim_line_start(window, row);
        window->cursor = bk_vim_byte_on_letter(
            window, (bk_vim_place){.row = row, .column = column});
        window->wants_again = true;
        // From where the first line ended to the end of all.
        bk_vim_change_marks(window, start + first_size, start + size);
        // It is two changes: where the first line ended, and in the line that went away.
        bk_vim_changes_add(window, start + first_size, window->change_tag);
        window->change_mark = bk_vim_line_next(window, row);
    }
    bk_vim_change_end(window);
    return is_done;
}

bool bk_vim_join_here(bk_vim_window *window, bool adds_spaces) {
    const uint32_t row = bk_vim_place_of(window, window->cursor).row;
    const uint32_t lines = bk_vim_row_last(window) - row + 1U; // From here on.
    const uint32_t count = bk_vim_count(window);
    BK_ASSERT(count > 0);
    BK_ASSERT(lines > 0);
    if (!bk_vim_join(window, row, count < 2 ? 2 : count, adds_spaces)) return false;
    if (count > 2 && count > lines) {
        // Vim keeps for `.` how many lines there were.
        window->pending.count_before = 0;
        window->pending.count = lines;
    }
    return true;
}

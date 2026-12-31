#define BLK_UNSTABLE
#include "vim/visual.h"

#include "base/assert.h"

#include "vim/area_keys.h"
#include "vim/edits.h"
#include "vim/folds.h"
#include "vim/insert.h"
#include "vim/key.h"
#include "vim/line.h"
#include "vim/lines.h"
#include "vim/near.h"
#include "vim/normal.h"
#include "vim/operators.h"
#include "vim/pending.h"
#include "vim/put.h"
#include "vim/scratch.h"
#include "vim/structs.h"
#include "vim/targets.h"

#include <stdbool.h>
#include <stddef.h>
#include <stdint.h>

/// After `$`, and `j` or `k` after it, a block takes each line up to its end. Any motion that has
/// its own column ends that, whatever the key is, for the column that `j` wants says it.
static bool visual_to_end(const bk_vim_window *window) {
    BK_ASSERT(window->buffer != NULL);
    BK_ASSERT(window->cursor <= bk_vim_size(window));
    return window->want == BK_VIM_COLUMN_MAX && !window->wants_again;
}

void bk_vim_visual_open(bk_vim_window *window, bk_vim_mode mode) {
    BK_ASSERT(bk_vim_is_visual(mode));
    BK_ASSERT(window->cursor <= bk_vim_size(window));
    (void)bk_vim_want(window); // On a tab it is still the column of Normal mode.
    window->anchor = window->cursor;
    window->area_is_new = true;
    window->mode = mode;
    window->block_columns = 0;
}

void bk_vim_visual_keep(bk_vim_window *window, const bk_vim_visual *visual) {
    bk_vim_buffer *buffer = window->buffer;
    BK_ASSERT(bk_vim_is_visual(visual->mode));
    BK_ASSERT(buffer != NULL);
    buffer->visual = *visual;
    buffer->visual.is_set = true;
    bk_vim_mark_set(window, &buffer->specials[BK_VIM_MARK_VISUAL_START], visual->start);
    bk_vim_mark_set(window, &buffer->specials[BK_VIM_MARK_VISUAL_END], visual->end);
}

bool bk_vim_visual_last(const bk_vim_window *window, bk_vim_visual *visual) {
    const bk_vim_buffer *buffer = window->buffer;
    BK_ASSERT(buffer != NULL);
    if (!buffer->visual.is_set) return false;
    *visual = buffer->visual;
    visual->start = bk_vim_mark_place(window, &buffer->specials[BK_VIM_MARK_VISUAL_START]);
    visual->end = bk_vim_mark_place(window, &buffer->specials[BK_VIM_MARK_VISUAL_END]);
    BK_ASSERT(bk_vim_is_visual(visual->mode));
    return visual->start != BK_VIM_NOWHERE && visual->end != BK_VIM_NOWHERE;
}

void bk_vim_visual_save(bk_vim_window *window) {
    BK_ASSERT(bk_vim_is_visual(window->mode));
    BK_ASSERT(window->anchor <= bk_vim_size(window));
    const bk_vim_visual visual = {.mode = window->mode,
        .start = window->anchor,
        .end = window->cursor,
        .want = bk_vim_want(window)};
    bk_vim_visual_keep(window, &visual);
}

/// `bk_vim_fold_select` may have left the cursor in a line that is folded, and an app opens a fold
/// that has the cursor inside.
static void visual_go_seen(bk_vim_window *window) {
    const uint32_t row = bk_vim_place_of(window, window->cursor).row;
    const uint32_t first = bk_vim_fold_of(window, row).first;
    BK_ASSERT(first <= row);
    if (first == row) return;
    const uint32_t column = bk_vim_row_column(window, first, bk_vim_want(window));
    window->cursor = bk_vim_byte_of(window, (bk_vim_place){.row = first, .column = column});
    BK_ASSERT(window->cursor <= bk_vim_size(window));
}

void bk_vim_visual_close(bk_vim_window *window) {
    if (!bk_vim_is_visual(window->mode)) return;
    bk_vim_visual_save(window);
    if (window->mode == BK_VIM_VISUAL_LINE) visual_go_seen(window);
    window->mode = BK_VIM_NORMAL;
    window->cursor = bk_vim_byte_on_letter(window, bk_vim_place_of(window, window->cursor));
    window->wants_again = true;
    BK_ASSERT(window->cursor <= bk_vim_size(window));
    BK_ASSERT(window->buffer->visual.is_set);
}

bool bk_vim_visual_again(bk_vim_window *window) {
    bk_vim_visual visual = {.mode = BK_VIM_NORMAL};
    BK_ASSERT(window->buffer != NULL);
    if (!bk_vim_visual_last(window, &visual)) return false;
    if (bk_vim_is_visual(window->mode)) {
        // The area that is there now is the last one, and `gv` again comes back to it.
        const bk_vim_visual now = {.mode = window->mode,
            .start = window->anchor,
            .end = window->cursor,
            .want = bk_vim_want(window)};
        bk_vim_visual_keep(window, &now);
    }
    window->mode = visual.mode;
    window->block_columns = 0;
    window->anchor = visual.start;
    window->cursor = visual.end;
    window->want = visual.want;
    window->wants_again = false;
    BK_ASSERT(window->cursor <= bk_vim_size(window));
    return true;
}

/// The first and the last column of the letter of a place.
static void visual_columns(
    const bk_vim_window *window, uint32_t place, uint32_t *first, uint32_t *last) {
    const bk_vim_place at = bk_vim_place_of(window, place);
    BK_ASSERT(place <= bk_vim_size(window));
    bk_vim_letter_edges(window, at, first, last);
    BK_ASSERT(*first <= *last);
}

static bk_vim_region visual_block(const bk_vim_window *window) {
    uint32_t anchor_first = 0;
    uint32_t anchor_last = 0;
    uint32_t cursor_first = 0;
    uint32_t cursor_last = 0;
    visual_columns(window, window->anchor, &anchor_first, &anchor_last);
    visual_columns(window, window->cursor, &cursor_first, &cursor_last);
    const uint32_t a = bk_vim_place_of(window, window->anchor).row;
    const uint32_t b = bk_vim_place_of(window, window->cursor).row;
    bk_vim_region region = {.start = {.row = a < b ? a : b},
        .end = {.row = a < b ? b : a},
        .left = anchor_first < cursor_first ? anchor_first : cursor_first,
        .right = anchor_last > cursor_last ? anchor_last : cursor_last,
        .kind = BK_VIM_BLOCK,
        .is_inclusive = true,
        .is_visual = true};
    if (window->block_columns > 0 && window->cursor == window->block_cursor) {
        region.left = anchor_first; // The last row may end before it.
        region.right = anchor_first + window->block_columns - 1U;
    }
    if (visual_to_end(window)) region.right = BK_VIM_COLUMN_MAX;
    BK_ASSERT(region.left <= region.right);
    BK_ASSERT(region.start.row <= region.end.row);
    return region;
}

bool bk_vim_visual_is_left(const bk_vim_window *window) {
    uint32_t anchor = 0;
    uint32_t cursor = 0;
    uint32_t last = 0;
    visual_columns(window, window->anchor, &anchor, &last);
    BK_ASSERT(anchor <= last);
    visual_columns(window, window->cursor, &cursor, &last);
    BK_ASSERT(cursor <= last);
    return cursor < anchor;
}

bk_vim_region bk_vim_visual_region(const bk_vim_window *window) {
    BK_ASSERT(bk_vim_is_visual(window->mode));
    if (window->mode == BK_VIM_VISUAL_BLOCK) return visual_block(window);
    bk_vim_place anchor = bk_vim_place_of(window, window->anchor);
    const bk_vim_place cursor = bk_vim_place_of(window, window->cursor);
    if (window->mode == BK_VIM_VISUAL_LINE) anchor.column = 0;
    const bool is_after = bk_vim_place_is_before(anchor, cursor);
    bk_vim_region region = {.start = is_after ? anchor : cursor,
        .end = is_after ? cursor : anchor,
        .kind = BK_VIM_LINES,
        .is_visual = true};
    BK_ASSERT(region.start.row <= region.end.row);
    if (window->mode == BK_VIM_VISUAL_LINE) return region;
    region.kind = BK_VIM_CHARS;
    region.is_inclusive = region.end.column < bk_vim_line_size(window, region.end.row);
    if (!region.is_inclusive && region.end.row < bk_vim_row_last(window)) {
        region.end = (bk_vim_place){.row = region.end.row + 1U};
        region.has_break = true;
    }
    return region;
}

bk_vim_letters bk_vim_block_letters(
    const bk_vim_window *window, uint32_t row, uint32_t left, uint32_t right) {
    bk_vim_near line = bk_vim_near_open(window, row);
    const uint32_t tab_size = bk_vim_tab_size(window);
    uint32_t column = 0;
    uint32_t at = 0;
    bk_vim_letters letters = {.start = line.size, .end = line.size, .is_short = true};
    BK_ASSERT(left <= right);
    while (at < line.size) {
        if (right != BK_VIM_COLUMN_MAX && column > right) {
            if (!letters.is_short) letters.end = at;
            break;
        }
        // Many letters at once, up to the one before the first column.
        const uint32_t plain = column < left ? bk_vim_near_plain(&line, at, left - column) : 0U;
        const uint32_t after = plain > 0 ? at + plain : bk_vim_near_after(&line, at);
        const uint32_t columns = plain > 0 ? plain : bk_vim_near_width(&line, at, column, tab_size);
        if (letters.is_short && column + columns > left) {
            letters.start = at;
            letters.is_short = false;
        }
        column += columns;
        at = after;
    }
    BK_ASSERT(letters.start <= letters.end);
    return letters;
}

/// How large the area is, for `.` and for a count before `v`.
static bk_vim_repeat visual_size(bk_vim_window *window) {
    const bk_vim_place anchor = bk_vim_place_of(window, window->anchor);
    const bk_vim_place cursor = bk_vim_place_of(window, window->cursor);
    const bool is_after = bk_vim_place_is_before(anchor, cursor);
    const bk_vim_place start = is_after ? anchor : cursor;
    const bk_vim_place end = is_after ? cursor : anchor;
    BK_ASSERT(bk_vim_is_visual(window->mode));
    BK_ASSERT(start.row <= end.row);
    bk_vim_repeat size = {
        .visual = window->mode, .rows = end.row - start.row, .to_end = visual_to_end(window)};
    uint32_t first = 0;
    uint32_t last = 0;
    uint32_t ignored = 0;
    if (window->mode == BK_VIM_VISUAL_BLOCK) {
        const bk_vim_region region = visual_block(window);
        first = region.left;
        last = size.to_end ? region.left : region.right;
    } else {
        visual_columns(window, bk_vim_byte_of(window, end), &ignored, &last);
        if (size.rows == 0) {
            visual_columns(window, bk_vim_byte_of(window, start), &first, &ignored);
        }
    }
    size.columns = last - first;
    window->vim->area = size;
    return size;
}

void bk_vim_visual_select(bk_vim_window *window, const bk_vim_repeat *size, uint32_t times) {
    const bk_vim_place from = bk_vim_place_of(window, window->cursor);
    const uint64_t rows_left = bk_vim_row_last(window) - from.row;
    const uint32_t before = bk_vim_want(window);
    BK_ASSERT(bk_vim_is_visual(size->visual));
    BK_ASSERT(times > 0);
    uint64_t rows = 0;
    if (size->visual != BK_VIM_VISUAL || size->rows > 0) {
        rows = ((uint64_t)size->rows + 1U) * times - 1U;
    }
    const uint32_t row = from.row + (uint32_t)(rows < rows_left ? rows : rows_left);
    uint64_t want = bk_vim_cursor_column(window, from) + (((uint64_t)size->columns + 1U) * times) -
                    1U;
    if (size->visual == BK_VIM_VISUAL && size->rows > 0) want = size->columns;
    if (size->to_end || want > BK_VIM_COLUMN_MAX) want = BK_VIM_COLUMN_MAX;
    const bool is_lines = size->visual == BK_VIM_VISUAL_LINE && !size->to_end;
    window->mode = size->visual;
    window->block_columns = 0;
    window->anchor = window->cursor;
    const uint32_t column = is_lines ? from.column : bk_vim_row_column(window, row, (uint32_t)want);
    const bk_vim_place to = bk_vim_in_line(window, (bk_vim_place){.row = row, .column = column});
    window->cursor = bk_vim_byte_of(window, to);
    // Where the cursor did not move, the column is still the one of Normal mode.
    window->want = is_lines ? before : (uint32_t)want;
    window->wants_again = is_lines && window->cursor != window->anchor;
}

void bk_vim_visual_repeat(bk_vim_window *window, const bk_vim_repeat *size, uint32_t times) {
    bk_vim_repeat own = *size;
    // After `$`, a block goes to the end of its lines, as in Vim.
    const bool is_block = size->visual == BK_VIM_VISUAL_BLOCK;
    if (is_block && visual_to_end(window)) own.to_end = true;
    bk_vim_visual_select(window, &own, times);
    BK_ASSERT(window->block_columns == 0);
    if (!is_block) return;
    const uint64_t columns = ((uint64_t)size->columns + 1U) * times;
    window->block_columns = columns < BK_VIM_COLUMN_MAX ? (uint32_t)columns : BK_VIM_COLUMN_MAX;
    window->block_cursor = window->cursor;
    BK_ASSERT(window->block_columns > 0);
}

void bk_vim_visual_start(bk_vim_window *window, bk_vim_mode mode, uint32_t count) {
    BK_ASSERT(bk_vim_is_visual(mode));
    BK_ASSERT(window->mode == BK_VIM_NORMAL);
    if (count > 0 && bk_vim_is_visual(window->vim->area.visual)) {
        // In the mode that the last one had, whatever the key is.
        const bk_vim_repeat size = window->vim->area;
        bk_vim_visual_select(window, &size, count);
        return;
    }
    bk_vim_visual_open(window, mode);
    if (count < 2) return;
    const bk_vim_move move = {
        .motion = mode == BK_VIM_VISUAL_LINE ? BK_VIM_MOTION_DOWN : BK_VIM_MOTION_RIGHT,
        .count = count - 1U};
    bk_vim_target target = {0};
    // There may be nothing after the cursor, and then the area has only that.
    if (bk_vim_motion_find(window, &move, &target)) bk_vim_motion_go(window, &target);
}

/// Leaves Visual mode with the cursor where the area starts.
static void visual_leave(bk_vim_window *window, const bk_vim_region *region) {
    bk_vim_place start = region->start;
    bk_vim_visual_save(window);
    window->mode = BK_VIM_NORMAL;
    if (region->kind == BK_VIM_BLOCK) {
        start.column = bk_vim_column_byte(window, start.row, region->left, true);
    }
    window->cursor = bk_vim_byte_of(window, start);
    BK_ASSERT(window->cursor <= bk_vim_size(window));
    BK_ASSERT(window->mode == BK_VIM_NORMAL);
}

/// The operators on lines do not take the line break where the area ends.
static bk_vim_region visual_lines(bk_vim_region region) {
    bk_vim_region own = region;
    BK_ASSERT(region.is_visual);
    if (!region.has_break) return own;
    BK_ASSERT(region.end.row > region.start.row);
    own.end.row -= 1U;
    own.has_break = false;
    return own;
}

bk_vim_region bk_vim_visual_take(bk_vim_window *window, bk_vim_operator op) {
    const bool has_lines = op == BK_VIM_OP_LEFT || op == BK_VIM_OP_RIGHT ||
                           op == BK_VIM_OP_FORMAT || op == BK_VIM_OP_WRAP;
    bk_vim_region region = bk_vim_visual_region(window);
    BK_ASSERT(op != BK_VIM_OP_NONE);
    if (has_lines) region = visual_lines(region);
    visual_leave(window, &region);
    BK_ASSERT(window->mode == BK_VIM_NORMAL);
    return region;
}

bool bk_vim_visual_operate(bk_vim_window *window, bk_vim_operator op) {
    const uint32_t count = bk_vim_count(window);
    const bool is_shift = op == BK_VIM_OP_LEFT || op == BK_VIM_OP_RIGHT;
    bk_vim_repeat size = visual_size(window);
    size.times = is_shift ? bk_vim_count_typed(window) : 0U;
    const uint32_t cursor = window->cursor;
    const bk_vim_region region = bk_vim_visual_take(window, op);
    BK_ASSERT(count > 0);
    BK_ASSERT(op < BK_VIM_OP_COMMENT);
    if (op == BK_VIM_OP_WRAP) window->cursor = cursor; // It stays on its letter.
    if (!bk_vim_operate(window, op, &region, window->pending.reg, is_shift ? count : 1U)) {
        // It starts where a line ends if all of the area is the end of a line.
        window->cursor = bk_vim_byte_on_letter(window, bk_vim_place_of(window, window->cursor));
        return false;
    }
    if (op == BK_VIM_OP_YANK || op == BK_VIM_OP_FORMAT) {
        return bk_vim_ended(window, true);
    }
    bk_vim_command_changed(window, &size);
    return true;
}

bool bk_vim_visual_join(bk_vim_window *window, bool adds_spaces) {
    const bk_vim_region region = visual_lines(bk_vim_visual_region(window));
    const bk_vim_repeat size = visual_size(window);
    const uint32_t rows = region.end.row - region.start.row + 1U;
    BK_ASSERT(rows > 0);
    visual_leave(window, &region);
    if (!bk_vim_join(window, region.start.row, rows < 2 ? 2 : rows, adds_spaces)) {
        window->wants_again = true; // The cursor goes to the start of the area.
        window->cursor = bk_vim_byte_on_letter(window, bk_vim_place_of(window, window->cursor));
        // `.` is this one also if there was no line to join.
        if (!window->vim->scratch.is_full) bk_vim_command_changed(window, &size);
        return false;
    }
    bk_vim_command_changed(window, &size);
    BK_ASSERT(window->mode == BK_VIM_NORMAL);
    return true;
}

void bk_vim_visual_leave(bk_vim_window *window) {
    bk_vim_pending *pending = &window->pending;
    BK_ASSERT(bk_vim_is_visual(window->mode));
    pending->area = visual_size(window);
    pending->area.times = bk_vim_count_typed(window);
    pending->is_of_area = true;
    bk_vim_visual_close(window);
    BK_ASSERT(window->mode == BK_VIM_NORMAL);
}

/// `size` is of the area before the change: `.` does it again over one as large.
static bool visual_changed(bk_vim_window *window, const bk_vim_repeat *size, bool is_done) {
    BK_ASSERT(window->mode == BK_VIM_NORMAL);
    if (is_done) bk_vim_command_changed(window, size);
    BK_ASSERT(!is_done || window->pending.keys_count == 0);
    return is_done;
}

bool bk_vim_visual_replace(bk_vim_window *window, const bk_vim_letter *letter) {
    const bk_vim_region region = bk_vim_visual_region(window);
    const bk_vim_repeat size = visual_size(window);
    const bk_vim_place anchor = bk_vim_place_of(window, window->anchor);
    const bk_vim_place cursor = bk_vim_place_of(window, window->cursor);
    BK_ASSERT(letter->size > 0);
    BK_ASSERT(region.is_visual);
    bk_vim_visual_save(window);
    window->mode = BK_VIM_NORMAL;
    const bool is_done = bk_vim_replace_region(window, &region, letter);
    if (is_done && letter->point != '\r' && letter->point != '\n') {
        // The area has other letters in the same columns, and `gv` selects them.
        bk_vim_mark *const marks = window->buffer->specials;
        const uint32_t start = bk_vim_byte_of(window, bk_vim_in_line(window, anchor));
        const uint32_t end = bk_vim_byte_of(window, bk_vim_in_line(window, cursor));
        bk_vim_mark_set(window, &marks[BK_VIM_MARK_VISUAL_START], start);
        bk_vim_mark_set(window, &marks[BK_VIM_MARK_VISUAL_END], end);
    }
    return visual_changed(window, &size, is_done);
}

bool bk_vim_visual_add(bk_vim_window *window, int64_t amount, bool grows) {
    const bk_vim_region region = bk_vim_visual_region(window);
    bk_vim_repeat size = visual_size(window);
    size.times = bk_vim_count_typed(window);
    BK_ASSERT(amount != 0);
    BK_ASSERT(region.is_visual);
    bk_vim_visual_save(window);
    window->mode = BK_VIM_NORMAL;
    return visual_changed(window, &size, bk_vim_add_region(window, &region, amount, grows));
}

bool bk_vim_visual_put(bk_vim_window *window, const bk_vim_put_how *put, bool keeps) {
    const bk_vim_region region = bk_vim_visual_region(window);
    const bk_vim_mode mode = window->mode;
    bk_vim_put_how how = *put;
    how.reg = window->pending.reg;
    how.count = bk_vim_count(window);
    const bool is_typed = how.reg == '.';
    // It is typed as an insert, and `.` takes an area as large, as in Neovim.
    if (is_typed) bk_vim_area_lose_keys(window);
    if (is_typed && mode != BK_VIM_VISUAL_LINE) {
        bk_vim_pending_clear(window);
        return bk_vim_put_typed(window, &region, mode, &how, keeps);
    }
    bk_vim_repeat size = visual_size(window);
    size.times = bk_vim_count_typed(window);
    bk_vim_visual_save(window);
    const uint64_t before = bk_vim_version(window);
    const bool is_done = is_typed ? bk_vim_put_typed(window, &region, mode, &how, keeps)
                                  : bk_vim_put_region(window, &region, mode, &how, keeps);
    BK_ASSERT(region.is_visual);
    if (window->vim->blocked.keys_again > 0) return true; // It waits for the clipboard.
    if (bk_vim_is_visual(window->mode)) window->mode = BK_VIM_NORMAL;
    if (is_done) { // The area went away, so `gv` selects what is in its place.
        bk_vim_mark *const marks = window->buffer->specials;
        const uint32_t start = bk_vim_mark_place(window, &marks[BK_VIM_MARK_START]);
        const uint32_t end = bk_vim_mark_place(window, &marks[BK_VIM_MARK_END]);
        if (start != BK_VIM_NOWHERE && end != BK_VIM_NOWHERE) {
            bk_vim_mark_set(window, &marks[BK_VIM_MARK_VISUAL_START], start);
            bk_vim_mark_set(window, &marks[BK_VIM_MARK_VISUAL_END], end);
        }
    }
    BK_ASSERT(window->mode == BK_VIM_NORMAL);
    // With nothing to put the area goes away, and that is what `.` does again.
    const bool is_gone = !is_done && bk_vim_version(window) != before;
    return visual_changed(window, &size, is_done || is_gone) && is_done;
}

/// `I` and `A` over letters or lines: at the start of the first line, or after the end.
static bool visual_insert_plain(bk_vim_window *window, bool is_append) {
    bk_vim_place start = bk_vim_place_of(window, window->anchor);
    bk_vim_place end = bk_vim_place_of(window, window->cursor);
    const bool to_end = visual_to_end(window);
    const uint32_t count = bk_vim_count(window);
    const bk_vim_repeat size = visual_size(window); // `.` does not write it so many times.
    start.column = 0;
    if (!bk_vim_place_is_before(start, end)) {
        const bk_vim_place other = start;
        start = end;
        end = other;
    }
    bk_vim_visual_save(window);
    window->mode = BK_VIM_NORMAL;
    uint32_t cursor = bk_vim_byte_of(window, start);
    if (is_append) {
        const bk_vim_place last = bk_vim_on_letter(window, end);
        uint32_t first_column = 0;
        uint32_t last_column = 0;
        uint32_t ignored = 0;
        if (!to_end) visual_columns(window, bk_vim_byte_of(window, end), &ignored, &last_column);
        if (!to_end && end.row == start.row) {
            visual_columns(window, cursor, &first_column, &ignored);
        }
        cursor = bk_vim_byte_of(window, last);
        if (bk_vim_line_size(window, last.row) > 0 && first_column != last_column) {
            cursor += bk_vim_letter_after(window, last) - last.column;
        }
    }
    BK_ASSERT(cursor <= bk_vim_size(window));
    window->cursor = cursor;
    bk_vim_change_begin(window);
    if (!bk_vim_insert_open(window, BK_VIM_INSERT_PLAIN, count, false)) {
        bk_vim_change_end(window);
        return false;
    }
    bk_vim_command_changed(window, &size); // With `.` it is an area as large as this one.
    BK_ASSERT(window->mode == BK_VIM_INSERT);
    return true;
}

static bool visual_insert(bk_vim_window *window, bool is_append) {
    BK_ASSERT(bk_vim_is_visual(window->mode));
    if (window->mode != BK_VIM_VISUAL_BLOCK) return visual_insert_plain(window, is_append);
    const bk_vim_region region = bk_vim_visual_region(window);
    const bk_vim_repeat size = visual_size(window); // `.` does not write it so many times.
    bk_vim_visual_save(window);
    window->mode = BK_VIM_NORMAL;
    if (!bk_vim_insert_block(window, &region, is_append, bk_vim_count(window))) return false;
    bk_vim_command_changed(window, &size);
    BK_ASSERT(window->mode == BK_VIM_INSERT);
    return true;
}

/// `O` of a block: the cursor goes to the other corner of its row, and the anchor in its own. The
/// column that a short line does not have is the one that `j` wants.
static void visual_other_corner(bk_vim_window *window) {
    bk_vim_place anchor = bk_vim_place_of(window, window->anchor);
    bk_vim_place cursor = bk_vim_place_of(window, window->cursor);
    uint32_t anchor_first = 0;
    uint32_t anchor_last = 0;
    uint32_t cursor_first = 0;
    uint32_t cursor_last = 0;
    BK_ASSERT(window->mode == BK_VIM_VISUAL_BLOCK);
    visual_columns(window, window->anchor, &anchor_first, &anchor_last);
    visual_columns(window, window->cursor, &cursor_first, &cursor_last);
    const uint32_t left = anchor_first < cursor_first ? anchor_first : cursor_first;
    const uint32_t right = anchor_last > cursor_last ? anchor_last : cursor_last;
    const bool is_right = bk_vim_column_byte(window, cursor.row, right, true) == cursor.column;
    BK_ASSERT(left <= right);
    window->want = is_right ? left : right;
    window->wants_again = false;
    cursor.column = bk_vim_column_byte(window, cursor.row, window->want, true);
    anchor.column = bk_vim_column_byte(window, anchor.row, is_right ? right : left, true);
    window->anchor = bk_vim_byte_of(window, anchor);
    window->cursor = bk_vim_byte_of(window, cursor);
}

/// `o`, and `O`, which in a block goes to the other corner of the same row.
static void visual_other_end(bk_vim_window *window, bool is_side) {
    const uint32_t anchor = window->anchor;
    const uint32_t cursor = window->cursor;
    BK_ASSERT(bk_vim_is_visual(window->mode));
    BK_ASSERT(anchor <= bk_vim_size(window));
    if (is_side && window->mode == BK_VIM_VISUAL_BLOCK) {
        visual_other_corner(window);
        return;
    }
    window->anchor = cursor;
    window->cursor = anchor;
    if (anchor != cursor || window->want == BK_VIM_COLUMN_MAX) window->wants_again = true;
}

static bool visual_mode(bk_vim_window *window, bk_vim_mode mode) {
    BK_ASSERT(bk_vim_is_visual(mode));
    BK_ASSERT(bk_vim_is_visual(window->mode));
    if (window->mode == mode) {
        (void)bk_vim_want(window);
        bk_vim_visual_close(window);
        window->wants_again = false; // `j` goes to the column that it had, and not as after Escape.
    } else {
        window->mode = mode;
    }
    return bk_vim_ended(window, true);
}

/// `:` and `!`, with the lines of the area.
static bool visual_open_line(bk_vim_window *window, uint32_t key) {
    const uint32_t count = bk_vim_count(window);
    BK_ASSERT(key == ':' || key == '!' || key == '/' || key == '?');
    BK_ASSERT(bk_vim_is_visual(window->mode));
    if (key == '/' || key == '?') {
        bk_vim_pending_clear(window);
        bk_vim_line_open(window, key, (bk_vim_text){0}, count);
        return true;
    }
    const bk_vim_region region = bk_vim_visual_region(window);
    (void)bk_vim_want(window);
    (void)visual_size(window);
    visual_leave(window, &region);
    window->cursor = bk_vim_byte_on_letter(window, bk_vim_place_of(window, window->cursor));
    window->wants_again = true;
    bk_vim_pending_clear(window);
    const bk_vim_text rows = key == '!' ? BK_VIM_TEXT("'<,'>!") : BK_VIM_TEXT("'<,'>");
    bk_vim_line_open(window, ':', rows, count);
    window->line.has_area = true;
    return true;
}

/// Which operator a key is, and how it changes the area before. BK_VIM_OP_NONE if it is not one.
static bk_vim_operator visual_operator(bk_vim_window *window, uint32_t key) {
    const bool is_block = window->mode == BK_VIM_VISUAL_BLOCK;
    BK_ASSERT(bk_vim_is_visual(window->mode));
    BK_ASSERT(window->pending.op == BK_VIM_OP_NONE);
    if (key == 'X' || key == 'D' || key == 'C' || key == 'S' || key == 'R' || key == 'Y') {
        const bool to_end = is_block && (key == 'D' || key == 'C');
        if (to_end) {
            window->want = BK_VIM_COLUMN_MAX;
            window->wants_again = false;
        } else if (!is_block || key == 'S' || key == 'R') {
            window->mode = BK_VIM_VISUAL_LINE;
        }
    }
    switch (key) {
    case 'd':
    case 'x':
    case 'X':
    case 'D':
    case BK_VIM_KEY_DELETE:
        return BK_VIM_OP_DELETE;
    case 'c':
    case 's':
    case 'C':
    case 'S':
    case 'R':
        return BK_VIM_OP_CHANGE;
    case 'y':
    case 'Y':
        return BK_VIM_OP_YANK;
    case '<':
        return BK_VIM_OP_LEFT;
    case '>':
        return BK_VIM_OP_RIGHT;
    case '=':
        return BK_VIM_OP_FORMAT;
    case '~':
        return BK_VIM_OP_TILDE;
    case 'u':
        return BK_VIM_OP_LOWER;
    case 'U':
        return BK_VIM_OP_UPPER;
    default:
        return BK_VIM_OP_NONE;
    }
}

/// `D`, `Y` and the others take lines, but the area that they leave for `gv` is the one of before.
static bool visual_operate(bk_vim_window *window, bk_vim_operator op, bk_vim_mode mode) {
    const bk_vim_mode now = window->mode;
    BK_ASSERT(bk_vim_is_visual(mode));
    BK_ASSERT(bk_vim_is_visual(now));
    const bool is_done = bk_vim_visual_operate(window, op);
    if (now != mode && !bk_vim_is_visual(window->mode)) window->buffer->visual.mode = mode;
    return is_done;
}

/// The key that `.` types for this one. The ones that take lines are the plain ones there, as in
/// Neovim 0.13.
static uint32_t visual_repeated(uint32_t key, bk_vim_operator op) {
    BK_ASSERT(key != BK_VIM_NOWHERE);
    BK_ASSERT(op < BK_VIM_OP_COMMENT);
    if (op == BK_VIM_OP_DELETE) return 'd';
    return op == BK_VIM_OP_CHANGE ? 'c' : key;
}

static bool visual_change_key(bk_vim_window *window, uint32_t key) {
    const bk_vim_mode mode = window->mode;
    const bk_vim_operator op = visual_operator(window, key);
    const int64_t count = bk_vim_count(window);
    BK_ASSERT(count > 0);
    // `.` types their whole name, for its keys may leave no area, and there `U` undoes the line.
    const bool is_case = key == '~' || key == 'u' || key == 'U';
    if (is_case && !bk_vim_pending_add(window, 'g', true)) return false;
    if (!bk_vim_pending_add(window, visual_repeated(key, op), true)) return false;
    if (op != BK_VIM_OP_NONE) return visual_operate(window, op, mode);
    switch (key) {
    case 'J':
        return bk_vim_visual_join(window, true);
    case 'p':
    case 'P':
        return bk_vim_visual_put(window, &(bk_vim_put_how){.is_before = key == 'P'}, key == 'P');
    case 'I':
    case 'A':
        return visual_insert(window, key == 'A');
    case BK_VIM_CTRL('a'):
        return bk_vim_visual_add(window, count, false);
    case BK_VIM_CTRL('x'):
        return bk_vim_visual_add(window, -count, false);
    default:
        break;
    }
    BK_ASSERT(bk_vim_is_visual(window->mode));
    return false;
}

bool bk_vim_visual_key(bk_vim_window *window, uint32_t key, bool is_typed) {
    BK_ASSERT(bk_vim_is_visual(window->mode));
    BK_ASSERT(window->pending.op == BK_VIM_OP_NONE);
    switch (key) {
    case BK_VIM_KEY_ESCAPE:
    case BK_VIM_CTRL('c'):
    case BK_VIM_CTRL('['):
        bk_vim_visual_close(window);
        return bk_vim_ended(window, true);
    case 'v':
        return visual_mode(window, BK_VIM_VISUAL);
    case 'V':
        return visual_mode(window, BK_VIM_VISUAL_LINE);
    case BK_VIM_CTRL('v'):
    case BK_VIM_CTRL('q'):
        return visual_mode(window, BK_VIM_VISUAL_BLOCK);
    case 'o':
    case 'O':
        visual_other_end(window, key == 'O');
        return bk_vim_ended(window, true);
    case ':':
    case '!':
    case '/':
    case '?':
        return visual_open_line(window, key);
    default:
        break;
    }
    bool is_done = false;
    if (bk_vim_scroll_key(window, key, &is_done)) return is_done;
    if (!bk_vim_key_is_letter(key) && key != BK_VIM_KEY_DELETE && key != BK_VIM_CTRL('a') &&
        key != BK_VIM_CTRL('x')) {
        return bk_vim_normal_unused(window, is_typed);
    }
    return visual_change_key(window, key);
}

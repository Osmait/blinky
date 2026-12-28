#define BLK_UNSTABLE
#include "vim/operators.h"

#include "base/assert.h"
#include "base/utf8.h"

#include "blinky_vim.h"
#include "vim/blocks.h"
#include "vim/changes.h"
#include "vim/edits.h"
#include "vim/events.h"
#include "vim/folds.h"
#include "vim/insert.h"
#include "vim/last_line.h"
#include "vim/letters.h"
#include "vim/line.h"
#include "vim/line_marks.h"
#include "vim/lines.h"
#include "vim/registers.h"
#include "vim/scratch.h"
#include "vim/structs.h"
#include "vim/wrap.h"

#include <stdbool.h>
#include <stddef.h>
#include <stdint.h>

uint32_t bk_vim_want(bk_vim_window *window) {
    if (!window->wants_again) return window->want;
    const bk_vim_place at = bk_vim_place_of(window, window->cursor);
    // A tab counts from its first column where a text or an area goes on from it.
    const bool inserts = window->mode == BK_VIM_INSERT || window->mode == BK_VIM_REPLACE;
    const bool is_before = bk_vim_is_visual(window->mode) && window->cursor <= window->anchor;
    const uint32_t column = inserts || is_before ? bk_vim_columns_at(window, at)
                                                 : bk_vim_cursor_column(window, at);
    window->want = column;
    window->wants_again = false;
    BK_ASSERT(window->want != BK_VIM_COLUMN_MAX);
    return column;
}

bk_vim_region bk_vim_region_lines(uint32_t first, uint32_t last) {
    BK_ASSERT(first <= last);
    BK_ASSERT(last != BK_VIM_NOWHERE);
    return (bk_vim_region){.start = {.row = first}, .end = {.row = last}, .kind = BK_VIM_LINES};
}

void bk_vim_region_bytes(
    const bk_vim_window *window, const bk_vim_region *region, uint32_t *start, uint32_t *end) {
    BK_ASSERT(region->kind == BK_VIM_CHARS);
    *start = bk_vim_byte_of(window, region->start);
    *end = bk_vim_byte_of(window, region->end);
    if (region->is_inclusive) {
        const uint32_t line_start = bk_vim_line_start(window, region->end.row);
        *end = line_start + bk_vim_letter_after(window, region->end);
        const bool is_at_end = region->end.column >= bk_vim_line_size(window, region->end.row);
        if (is_at_end && region->is_visual) {
            *end = bk_vim_line_next(window, region->end.row);
        }
    }
    if (*end < *start) *end = *start;
    BK_ASSERT(*end <= bk_vim_size(window));
}

void bk_vim_region_columns(
    const bk_vim_window *window, const bk_vim_region *region, uint32_t *left, uint32_t *right) {
    BK_ASSERT(region->kind == BK_VIM_BLOCK);
    *left = region->left;
    *right = region->right;
    if (region->right != BK_VIM_COLUMN_MAX) return;
    uint32_t longest = 0;
    for (uint32_t row = region->start.row; row <= region->end.row; row += 1) {
        const uint32_t columns = bk_vim_columns_in(window, row);
        if (columns > longest) longest = columns;
    }
    *right = longest > *left ? longest : *left;
    BK_ASSERT(*left <= *right);
}

void bk_vim_block_marks(const bk_vim_window *window, const bk_vim_region *region) {
    const uint32_t first = region->start.row;
    const uint32_t last = region->end.row;
    BK_ASSERT(region->kind == BK_VIM_BLOCK);
    BK_ASSERT(first <= last);
    const uint32_t start = bk_vim_line_start(window, first) +
                           bk_vim_column_byte(window, first, region->left, true);
    const uint32_t end = bk_vim_line_start(window, last) +
                         bk_vim_column_byte(window, last, region->right, true);
    bk_vim_change_marks(window, start < end ? start : end, end);
}

bk_vim_block bk_vim_region_block(const bk_vim_window *window, uint32_t left, uint32_t right) {
    BK_ASSERT(left <= right);
    BK_ASSERT(right != BK_VIM_COLUMN_MAX);
    return (bk_vim_block){.left = left, .right = right, .tab_size = bk_vim_tab_size(window)};
}

uint32_t bk_vim_line_column(const bk_vim_window *window, uint32_t row, uint32_t want) {
    BK_ASSERT(row <= bk_vim_row_last(window));
    if (window->vim->options.starts_line) return bk_vim_first_column(window, row);
    if (want == BK_VIM_COLUMN_MAX) return bk_vim_last_column(window, row);
    const uint32_t column = bk_vim_column_byte(window, row, want, false);
    BK_ASSERT(column <= bk_vim_line_size(window, row));
    return column;
}

void bk_vim_old_column(bk_vim_window *window, const bk_vim_region *region) {
    if (window->vim->options.starts_line || region->kind != BK_VIM_LINES) return;
    if (region->is_adjusted) return;
    const uint32_t row = bk_vim_place_of(window, window->cursor).row;
    BK_ASSERT(row <= bk_vim_row_last(window));
    const uint32_t old = window->command_want;
    window->cursor = bk_vim_line_start(window, row) + bk_vim_line_column(window, row, old);
    window->want = old;
    window->wants_again = false;
    // After CTRL-O that column may be after the last letter.
    const bool is_past = old >
                         bk_vim_cursor_column(window, bk_vim_place_of(window, window->cursor));
    if (is_past) bk_vim_insert_goes_on(window, bk_vim_line_end(window, row));
    BK_ASSERT(window->cursor <= bk_vim_size(window));
}

/// The text of a region, as a register keeps it.
static bk_vim_register_text operators_text(
    const bk_vim_window *window, const bk_vim_region *region) {
    BK_ASSERT(region->start.row <= region->end.row);
    bk_vim_register_text text = {.kind = region->kind};
    bk_vim_build build = bk_vim_build_open(&window->vim->scratch);
    if (region->kind == BK_VIM_CHARS) {
        uint32_t start = 0;
        uint32_t end = 0;
        bk_vim_region_bytes(window, region, &start, &end);
        text.text = bk_vim_copy(window, start, end);
        return text;
    }
    if (region->kind == BK_VIM_LINES) {
        // As one piece, and with a line break after the last line.
        const uint32_t start = bk_vim_line_start(window, region->start.row);
        const uint32_t end = bk_vim_line_end(window, region->end.row);
        bk_vim_build_add(&build, bk_vim_copy(window, start, end));
        bk_vim_build_fill(&build, '\n', 1);
        text.text = bk_vim_build_text(&build);
        return text;
    }
    uint32_t left = 0;
    uint32_t right = 0;
    bk_vim_region_columns(window, region, &left, &right);
    for (uint32_t row = region->start.row; row <= region->end.row; row += 1) {
        if (row > region->start.row) bk_vim_build_fill(&build, '\n', 1);
        const bk_vim_text line = bk_vim_line(window, row);
        bk_vim_block block = bk_vim_region_block(window, left, right);
        bk_vim_block_find(&block, line, BK_VIM_BLOCK_YANK);
        bk_vim_block_yank(&build, line, &block);
    }
    text.text = bk_vim_build_text(&build);
    const bool has_end = region->right == BK_VIM_COLUMN_MAX && right > left;
    text.width = right - left + (has_end ? 0U : 1U); // The end of a line is no letter.
    BK_ASSERT(text.width > 0);
    return text;
}

/// Asks the app to write the clipboards that a command with this register wrote here.
static bool operators_tell_clipboards(bk_vim_window *window, uint32_t reg) {
    const uint32_t clipboards = window->vim->options.clipboard;
    const bool has_plus = reg == '+' || (reg == 0 && (clipboards & BK_VIM_CLIPBOARD_PLUS) != 0);
    const bool has_star = reg == '*' || (reg == 0 && (clipboards & BK_VIM_CLIPBOARD_STAR) != 0);
    BK_ASSERT(clipboards <= (BK_VIM_CLIPBOARD_STAR | BK_VIM_CLIPBOARD_PLUS));
    BK_ASSERT(window->id > 0);
    if (has_plus && !bk_vim_request_clipboard(window, '+')) return false;
    return !has_star || bk_vim_request_clipboard(window, '*');
}

bool bk_vim_delete_keep(bk_vim_window *window, const bk_vim_region *region, uint32_t reg) {
    struct blk_vim *vim = window->vim;
    BK_ASSERT(region->start.row <= region->end.row);
    if (reg == '_') return true;
    const bk_vim_register_text text = operators_text(window, region);
    if (vim->scratch.is_full) return false;
    const bool has_lines = region->start.row != region->end.row ||
                           bk_vim_text_find(text.text, 0, '\n') < text.text.size;
    const bool is_kept = bk_vim_register_delete(
        &vim->registers, reg, vim->options.clipboard, &text, has_lines, region->is_big);
    if (!is_kept) vim->scratch.is_full = true;
    BK_ASSERT(is_kept || vim->scratch.is_full);
    return is_kept && operators_tell_clipboards(window, reg);
}

static bool operators_delete_chars(
    bk_vim_window *window, const bk_vim_region *region, uint32_t reg) {
    uint32_t start = 0;
    uint32_t end = 0;
    bk_vim_region_bytes(window, region, &start, &end);
    if (start == end) { // Nothing is deleted, so the registers stay.
        window->cursor = bk_vim_byte_on_letter(window, region->start);
        return true;
    }
    BK_ASSERT(start <= end);
    // What has no room for its edit does not write the register either.
    if (!bk_vim_change_fits(window, start, end, (bk_vim_text){0})) return false;
    if (!bk_vim_delete_keep(window, region, reg)) return false;
    if (region->end.row > region->start.row + 1U) { // The first line and the last one are joined.
        bk_vim_marks_leave(window, region->start.row + 1U, region->end.row - 1U);
    }
    // Where a line went away, `. is in the one after it.
    const uint32_t row = bk_vim_place_of(window, end).row;
    const uint32_t rest = row > region->start.row ? bk_vim_line_next(window, row) - end : 0U;
    bk_vim_change_begin(window);
    bk_vim_change_at(window, start + rest);
    const bool is_done = bk_vim_change_gone(window, start, end);
    // And the letters that went away before that are another change.
    if (is_done && row > region->start.row) {
        bk_vim_changes_add(window, start, window->change_tag);
    }
    bk_vim_change_end(window);
    if (!is_done) return false;
    window->cursor = bk_vim_byte_on_letter(window, bk_vim_place_of(window, start));
    bk_vim_change_marks(window, start, start);
    BK_ASSERT(window->cursor <= start);
    return true;
}

/// All the lines went away, and the empty one that is there is not a line of the text.
static bool operators_has_none(const bk_vim_window *window) {
    BK_ASSERT(window->buffer != NULL);
    const bool has_none = window->buffer->version_emptied == bk_vim_version(window);
    BK_ASSERT(!has_none || bk_vim_size(window) == 0);
    return has_none;
}

static bool operators_delete_lines(
    bk_vim_window *window, const bk_vim_region *region, uint32_t reg) {
    const uint32_t last = bk_vim_row_last(window);
    BK_ASSERT(region->end.row <= last);
    if (operators_has_none(window)) return true;
    uint32_t start = bk_vim_line_start(window, region->start.row);
    const uint32_t end = bk_vim_line_next(window, region->end.row);
    // The last line takes the line break before it, so that no empty line is left.
    if (region->end.row == last && region->start.row > 0) start -= 1U;
    if (!bk_vim_change_fits(window, start, end, (bk_vim_text){0})) return false;
    if (!bk_vim_delete_keep(window, region, reg)) return false;
    if (end > start) {
        bk_vim_marks_leave(window, region->start.row, region->end.row);
        // With the last lines, the line before them.
        const bool has_line = end > bk_vim_line_start(window, region->start.row);
        const uint32_t row = region->start.row;
        bk_vim_change_at(window, has_line && region->end.row == last && row > 0
                                     ? bk_vim_line_start(window, row - 1U)
                                     : start);
        if (!bk_vim_change(window, start, end, (bk_vim_text){0})) return false;
    }
    bk_vim_last_line_forget(window);
    if (region->start.row == 0 && region->end.row == last) {
        window->buffer->version_emptied = bk_vim_version(window);
    }
    const uint32_t last_now = bk_vim_row_last(window);
    // What went away may leave the end of a fold as the last line.
    const uint32_t row = region->start.row <= last_now ? region->start.row
                                                       : bk_vim_fold_of(window, last_now).first;
    const uint32_t line = bk_vim_line_start(window, row);
    window->cursor = bk_vim_byte_on_letter(
        window, (bk_vim_place){.row = row, .column = bk_vim_first_column(window, row)});
    bk_vim_old_column(window, region);
    bk_vim_change_marks(window, line, line);
    BK_ASSERT(window->cursor <= bk_vim_size(window));
    return true;
}

/// The place of a column in a row, or the end of its line.
static uint32_t operators_column(const bk_vim_window *window, uint32_t row, uint32_t column) {
    const uint32_t start = bk_vim_line_start(window, row);
    const uint32_t size = bk_vim_line_size(window, row);
    BK_ASSERT(start <= bk_vim_size(window));
    BK_ASSERT(size < BK_VIM_COLUMN_MAX);
    return start + (column < size ? column : size);
}

static bool operators_delete_block(
    bk_vim_window *window, const bk_vim_region *region, uint32_t reg) {
    const uint32_t top = region->start.row;
    uint32_t left = 0;
    uint32_t right = 0;
    bk_vim_region_columns(window, region, &left, &right);
    bk_vim_edits edits = bk_vim_edits_open_rows(window, region->start.row, region->end.row);
    uint32_t cursor = BK_VIM_COLUMN_MAX;
    for (uint32_t row = top; row <= region->end.row; row += 1) {
        const bk_vim_text line = bk_vim_line(window, row);
        bk_vim_block block = bk_vim_region_block(window, left, right);
        bk_vim_block_find(&block, line, BK_VIM_BLOCK_DELETE);
        if (row == top && block.bytes > 0) cursor = block.start + block.spaces_before;
        if (block.bytes == 0) continue;
        const uint32_t start = bk_vim_line_start(window, row) + block.start;
        bk_vim_build spaces = bk_vim_build_open(&window->vim->scratch);
        bk_vim_build_fill(&spaces, ' ', block.spaces_before + block.spaces_after);
        bk_vim_edits_add(&edits, start, start + block.bytes, bk_vim_build_text(&spaces));
    }
    const uint32_t mark = bk_vim_column_byte(window, top, left, true);
    if (!bk_vim_edits_fit(window, &edits)) return false;
    if (!bk_vim_delete_keep(window, region, reg)) return false;
    if (!bk_vim_edits_apply(window, &edits)) return false;
    if (cursor == BK_VIM_COLUMN_MAX) cursor = bk_vim_column_byte(window, top, left, true);
    window->cursor = bk_vim_byte_on_letter(window, (bk_vim_place){.row = top, .column = cursor});
    bk_vim_change_marks(window, operators_column(window, top, mark),
        operators_column(window, region->end.row, mark));
    BK_ASSERT(window->cursor <= bk_vim_size(window));
    return true;
}

/// Undo goes back to the start of the region, and not to where the cursor was.
static void operators_undo_there(bk_vim_window *window, const bk_vim_region *region) {
    BK_ASSERT(region->start.row <= region->end.row);
    if (window->change_depth > 0) return;
    bk_vim_place start = region->start;
    if (region->kind == BK_VIM_BLOCK) {
        start.column = bk_vim_column_byte(window, start.row, region->left, true);
    }
    window->change_next_cursor = bk_vim_byte_of(window, start);
    BK_ASSERT(window->change_next_cursor <= bk_vim_size(window));
}

bool bk_vim_delete(bk_vim_window *window, const bk_vim_region *region, uint32_t reg) {
    BK_ASSERT(region->start.row <= region->end.row);
    operators_undo_there(window, region);
    bk_vim_change_begin(window);
    bool is_done = false;
    if (region->kind == BK_VIM_CHARS) {
        is_done = operators_delete_chars(window, region, reg);
    } else if (region->kind == BK_VIM_LINES) {
        is_done = operators_delete_lines(window, region, reg);
    } else {
        is_done = operators_delete_block(window, region, reg);
    }
    bk_vim_change_end(window);
    window->wants_again = true;
    BK_ASSERT(window->cursor <= bk_vim_size(window));
    return is_done;
}

/// A yank leaves `] at the last letter that it took.
static uint32_t operators_yank_end(const bk_vim_window *window, uint32_t start, uint32_t end) {
    BK_ASSERT(start <= end);
    if (start == end) return end;
    const bk_vim_place place = bk_vim_place_of(window, end);
    if (place.column == 0) return end - 1U;
    const uint32_t last = bk_vim_letter_before(window, place);
    BK_ASSERT(last < place.column);
    return end - place.column + last;
}

bool bk_vim_yank(bk_vim_window *window, const bk_vim_region *region, uint32_t reg) {
    struct blk_vim *vim = window->vim;
    const bk_vim_register_text text = operators_text(window, region);
    if (vim->scratch.is_full ||
        !bk_vim_register_yank(&vim->registers, reg, vim->options.clipboard, &text)) {
        vim->scratch.is_full = true;
        return false;
    }
    if (!operators_tell_clipboards(window, reg)) return false;
    uint32_t start = bk_vim_line_start(window, region->start.row);
    uint32_t end = bk_vim_line_end(window, region->end.row);
    bk_vim_place cursor = region->start;
    if (region->kind == BK_VIM_CHARS) {
        bk_vim_region_bytes(window, region, &start, &end);
        end = operators_yank_end(window, start, end);
    } else if (region->kind == BK_VIM_BLOCK) {
        cursor.column = bk_vim_column_byte(window, cursor.row, region->left, true);
    }
    window->cursor = bk_vim_byte_on_letter(window, cursor);
    window->wants_again = true;
    if (reg == '_') return true; // Nothing was taken, so the marks stay.
    const uint32_t rows = region->end.row - region->start.row + 1U;
    if (region->kind != BK_VIM_CHARS && rows > vim->options.report) {
        const bool is_block = region->kind == BK_VIM_BLOCK;
        const bk_vim_text before = is_block ? BK_VIM_TEXT("block of ") : (bk_vim_text){0};
        bk_vim_say_lines(window, before, rows, BK_VIM_TEXT("yanked"));
    }
    BK_ASSERT(start <= end);
    if (region->kind == BK_VIM_BLOCK) {
        bk_vim_block_marks(window, region);
    } else {
        bk_vim_change_marks(window, start, end);
    }
    const bk_vim_event event = {.kind = BLK_VIM_EVENT_YANK,
        .window = window->id,
        .start = start,
        .end = end,
        .line_first = region->start.row,
        .line_last = region->end.row,
        .text_kind = region->kind};
    (void)bk_vim_event_add(vim, &event, (bk_vim_text){0}, (bk_vim_text){0});
    BK_ASSERT(window->cursor <= bk_vim_size(window));
    return true;
}

static bool operators_change_chars(
    bk_vim_window *window, const bk_vim_region *region, uint32_t reg) {
    uint32_t start = 0;
    uint32_t end = 0;
    bk_vim_region_bytes(window, region, &start, &end);
    BK_ASSERT(start <= end);
    if (!bk_vim_change_fits(window, start, end, (bk_vim_text){0})) return false;
    // `C` in an empty line leaves nothing in the register. `s`, and a selection, leave it as it
    // was.
    const bool is_empty_kept = region->is_inclusive && !region->is_visual;
    const bool is_kept = start != end || (is_empty_kept && !operators_has_none(window));
    if (is_kept && !bk_vim_delete_keep(window, region, reg)) return false;
    if (region->end.row > region->start.row + 1U) {
        bk_vim_marks_leave(window, region->start.row + 1U, region->end.row - 1U);
    }
    if (start != end && !bk_vim_change_gone(window, start, end)) return false;
    window->cursor = start;
    bk_vim_change_marks(window, start, start);
    bk_vim_insert_open(window, BK_VIM_INSERT_CHANGE, 1, false);
    BK_ASSERT(window->mode == BK_VIM_INSERT);
    return true;
}

static bool operators_change_lines(
    bk_vim_window *window, const bk_vim_region *region, uint32_t reg) {
    const uint32_t row = region->start.row;
    const uint32_t start = bk_vim_line_start(window, row);
    // The indentation of the first line stays, as it is written.
    const uint32_t indent = window->buffer->options.indents ? bk_vim_first_letter(window, row) : 0;
    const uint32_t end = bk_vim_line_end(window, region->end.row);
    BK_ASSERT(start + indent <= end);
    if (!bk_vim_change_fits(window, start + indent, end, (bk_vim_text){0})) return false;
    if (!operators_has_none(window) && !bk_vim_delete_keep(window, region, reg)) return false;
    if (region->end.row > row) bk_vim_marks_leave(window, row + 1U, region->end.row);
    if (start + indent < end && !bk_vim_change_gone(window, start + indent, end)) return false;
    if (region->end.row > row) bk_vim_last_line_forget(window);
    window->cursor = start + indent;
    bk_vim_change_marks(window, start, start);
    bk_vim_insert_open(window, BK_VIM_INSERT_CHANGE, 1, false);
    if (window->buffer->options.indents) window->insert.indent_row = row;
    BK_ASSERT(window->mode == BK_VIM_INSERT);
    return true;
}

/// The lines that get to the block, or end where it starts, have the new text there.
static bool operators_change_block(
    bk_vim_window *window, const bk_vim_region *region, uint32_t reg) {
    uint32_t left = 0;
    uint32_t right = 0;
    bk_vim_region_columns(window, region, &left, &right);
    const uint32_t rows = region->end.row - region->start.row + 1U;
    uint32_t *places = bk_vim_scratch_take(&window->vim->scratch, (uint64_t)rows * 4U);
    if (places == NULL) return false;
    uint32_t count = 0;
    for (uint32_t row = region->start.row; row <= region->end.row; row += 1) {
        if (bk_vim_columns_in(window, row) < left) continue;
        places[count] = row;
        count += 1;
    }
    const bool deletes = reg == 0 || bk_vim_register_is_writable(reg);
    if (deletes && !bk_vim_delete(window, region, reg)) return false;
    uint32_t main = 0;
    for (uint32_t index = 0; index < count; index += 1) {
        const uint32_t row = places[index];
        if (row == region->start.row) main = index;
        places[index] = bk_vim_line_start(window, row) +
                        bk_vim_column_byte(window, row, left, true);
    }
    if (count == 0) { // No line gets to the block: the text goes where the cursor is.
        bk_vim_insert_open(window, BK_VIM_INSERT_BLOCK_CHANGE, 1, false);
        return true;
    }
    const bk_vim_insert_rows inserted = {.places = places, .count = count, .main = main};
    BK_ASSERT(main < rows);
    BK_ASSERT(count <= rows);
    return bk_vim_insert_open_rows(window, BK_VIM_INSERT_BLOCK_CHANGE, 1, &inserted);
}

/// The change of an insert stays open until it ends, so it is one step of undo with it.
static bool operators_change(bk_vim_window *window, const bk_vim_region *region, uint32_t reg) {
    BK_ASSERT(region->start.row <= region->end.row);
    if (window->change_depth == 0 && region->kind == BK_VIM_LINES &&
        region->end.row > region->start.row) {
        // Vim deletes from the second line on first, and that is where undo goes.
        const uint32_t row = region->start.row + 1U;
        window->change_next_cursor = operators_column(window, row, region->start.column);
    }
    bk_vim_change_begin(window);
    bool is_done = false;
    if (region->kind == BK_VIM_CHARS) {
        is_done = operators_change_chars(window, region, reg);
    } else if (region->kind == BK_VIM_LINES) {
        is_done = operators_change_lines(window, region, reg);
    } else {
        is_done = operators_change_block(window, region, reg);
    }
    if (!is_done) bk_vim_change_end(window);
    BK_ASSERT(!is_done || window->mode == BK_VIM_INSERT);
    return is_done;
}

static uint32_t operators_case(bk_vim_operator op, uint32_t letter) {
    BK_ASSERT(letter <= 0x10FFFFU);
    if (letter == BK_VIM_MARK_IOTA) return letter;
    if (op == BK_VIM_OP_LOWER) return bk_vim_lower(letter);
    if (op == BK_VIM_OP_UPPER) return bk_vim_upper(letter);
    if (op == BK_VIM_OP_TILDE) return bk_vim_other_case(letter);
    BK_ASSERT(op == BK_VIM_OP_ROT13);
    if (!bk_vim_is_alpha(letter)) return letter;
    const uint32_t first = letter >= 'a' ? 'a' : 'A';
    return first + ((letter - first + 13U) % 26U);
}

/// The same text in another case. NULL bytes if it is the same.
static bk_vim_text operators_case_text(
    const bk_vim_window *window, bk_vim_operator op, bk_vim_text text) {
    bk_vim_build build = bk_vim_build_open(&window->vim->scratch);
    uint32_t at = 0;
    while (at < text.size) {
        const uint32_t point = bk_utf8_point(text.bytes + at);
        bk_vim_build_letter(&build, operators_case(op, point));
        at += bk_utf8_point_bytes(point);
    }
    BK_ASSERT(at == text.size);
    BK_ASSERT(build.size <= build.room);
    return bk_vim_build_text(&build);
}

/// What has the same letters is a step of undo, and no change.
static void operators_case_add(bk_vim_window *window, bk_vim_edits *edits, bk_vim_operator op,
    uint32_t start, bk_vim_text text) {
    const bk_vim_text wanted = operators_case_text(window, op, text);
    BK_ASSERT(start + text.size <= bk_vim_size(window));
    BK_ASSERT(edits->count == 0 || edits->all != NULL);
    edits->are_same = edits->are_same && bk_vim_text_is(wanted, text);
    bk_vim_edits_add(edits, start, start + text.size, wanted);
}

/// An exclusive end is moved back, as `op_tilde` does. In the first column that is the line
/// before, and then all of the line changes.
static bk_vim_region operators_case_region(
    const bk_vim_window *window, const bk_vim_region *region) {
    bk_vim_region own = *region;
    BK_ASSERT(own.start.row <= own.end.row);
    if (own.kind != BK_VIM_CHARS || own.is_inclusive || own.is_visual) return own;
    if (own.end.column != 0 || !bk_vim_place_is(own.start, own.end)) return own;
    if (own.start.row == 0) {
        own.is_inclusive = true;
    } else {
        own.end.column = bk_vim_line_size(window, own.start.row);
    }
    BK_ASSERT(own.start.row == own.end.row);
    return own;
}

static bool operators_case_change(
    bk_vim_window *window, bk_vim_operator op, const bk_vim_region *region) {
    const bk_vim_region own = operators_case_region(window, region);
    bk_vim_edits edits = bk_vim_edits_open_rows(window, own.start.row, own.end.row);
    edits.are_same = true;
    uint32_t start = bk_vim_line_start(window, own.start.row);
    bk_vim_place cursor = own.start;
    if (own.kind == BK_VIM_CHARS) {
        uint32_t end = 0;
        bk_vim_region_bytes(window, &own, &start, &end);
        const bk_vim_text text = bk_vim_copy(window, start, end);
        operators_case_add(window, &edits, op, start, text);
    } else if (own.kind == BK_VIM_LINES) {
        for (uint32_t row = own.start.row; row <= own.end.row; row += 1) {
            const uint32_t line = bk_vim_line_start(window, row);
            const bk_vim_text text = bk_vim_line(window, row);
            operators_case_add(window, &edits, op, line, text);
        }
    } else {
        uint32_t left = 0;
        uint32_t right = 0;
        bk_vim_region_columns(window, &own, &left, &right);
        cursor.column = bk_vim_column_byte(window, cursor.row, own.left, true);
        for (uint32_t row = own.start.row; row <= own.end.row; row += 1) {
            const bk_vim_text line = bk_vim_line(window, row);
            bk_vim_block block = bk_vim_region_block(window, left, right);
            bk_vim_block_find(&block, line, BK_VIM_BLOCK_YANK);
            const uint32_t at = bk_vim_line_start(window, row) + block.start;
            const bk_vim_text text = bk_vim_text_part(line, block.start, block.start + block.bytes);
            operators_case_add(window, &edits, op, at, text);
        }
    }
    window->cursor = bk_vim_byte_on_letter(window, cursor);
    const uint32_t line = bk_vim_line_start(window, own.start.row);
    bk_vim_change_at(window, own.kind == BK_VIM_CHARS ? start : line);
    if (!bk_vim_edits_apply(window, &edits)) return false;
    window->cursor = bk_vim_byte_on_letter(window, bk_vim_place_of(window, window->cursor));
    if (own.kind == BK_VIM_BLOCK) {
        bk_vim_block_marks(window, &own);
        return true;
    }
    // The end is the last letter that changed.
    const blk_edit *edit = &edits.all[edits.count - 1U];
    const uint32_t end = bk_vim_edits_move(&edits, (uint32_t)edit->start, false) +
                         (uint32_t)edit->text_bytes;
    bk_vim_place last = bk_vim_place_of(window, end);
    if (last.column > 0) last.column = bk_vim_letter_before(window, last);
    const uint32_t from = (uint32_t)edits.all[0].start;
    const uint32_t letter = bk_vim_byte_of(window, last);
    bk_vim_change_marks(window, from < letter ? from : letter, letter);
    BK_ASSERT(window->cursor <= bk_vim_size(window));
    BK_ASSERT(edits.count <= edits.room);
    return true;
}

/// `[ and `] after a shift: where the region started, and the last letter of its last line.
static void operators_shift_marks(const bk_vim_window *window, bk_vim_place start, uint32_t last) {
    const uint32_t size = bk_vim_line_size(window, start.row);
    const uint32_t end = bk_vim_line_end(window, last);
    if (start.column > size) start.column = size;
    BK_ASSERT(start.row <= last);
    BK_ASSERT(end <= bk_vim_size(window));
    const uint32_t letter = bk_vim_byte_on_letter(window, bk_vim_place_of(window, end));
    const uint32_t from = bk_vim_byte_of(window, start);
    bk_vim_change_marks(window, from < letter ? from : letter, letter);
}

static bool operators_shift(
    bk_vim_window *window, const bk_vim_region *region, bool is_left, uint32_t count) {
    const uint32_t first = region->start.row;
    const uint32_t last = region->end.row;
    const uint32_t want = window->want;
    const uint32_t amount = region->is_visual ? count : 1U;
    bk_vim_place start = {.row = first};
    // An area of lines starts in the first column, and a motion where it was or where it went.
    if (region->kind != BK_VIM_LINES || !region->is_visual) start.column = region->start.column;
    if (region->kind == BK_VIM_BLOCK) {
        start.column = bk_vim_column_byte(window, first, region->left, true);
    }
    BK_ASSERT(amount > 0);
    if (region->kind == BK_VIM_BLOCK) {
        if (!bk_vim_shift_block(window, region, is_left, amount)) return false;
        // It does not go with the text that moved.
        window->cursor = bk_vim_byte_on_letter(window, start);
    } else {
        if (!bk_vim_shift(window, first, last, is_left, amount)) return false;
        window->cursor = bk_vim_line_start(window, first) + bk_vim_line_column(window, first, want);
        bk_vim_old_column(window, region);
    }
    operators_shift_marks(window, start, last);
    bk_vim_shift_say(window, last - first + 1U, is_left, amount);
    BK_ASSERT(window->cursor <= bk_vim_size(window));
    return true;
}

/// `!`, that opens the line of its command, and the operators that are not here.
static bool operators_without_edits(
    bk_vim_window *window, bk_vim_operator op, const bk_vim_region *region) {
    const uint32_t rows = region->end.row - region->start.row;
    BK_ASSERT(window->mode == BK_VIM_NORMAL);
    BK_ASSERT(region->start.row <= region->end.row);
    if (op == BK_VIM_OP_MISSING) {
        window->cursor = bk_vim_byte_on_letter(window, region->start);
        bk_vim_fail(window, BK_VIM_TEXT("This operator is not here"), (bk_vim_text){0});
        return false;
    }
    window->cursor = bk_vim_byte_of(window, region->start);
    bk_vim_build build = bk_vim_build_open(&window->vim->scratch);
    bk_vim_build_letter(&build, '.');
    if (rows > 0) {
        bk_vim_build_add(&build, BK_VIM_TEXT(",.+"));
        bk_vim_build_number(&build, rows, 10);
    }
    bk_vim_build_letter(&build, '!');
    const bk_vim_text line = bk_vim_build_text(&build);
    if (!window->vim->scratch.is_full) bk_vim_line_open(window, ':', line, 1);
    return !window->vim->scratch.is_full;
}

/// A block in an empty line has nothing to delete, so the registers stay. `c` empties them there.
static bool operators_is_nothing(const bk_vim_window *window, const bk_vim_region *region) {
    BK_ASSERT(region->start.row <= region->end.row);
    BK_ASSERT(region->end.row <= bk_vim_row_last(window));
    if (region->kind != BK_VIM_BLOCK || region->start.row != region->end.row) return false;
    return bk_vim_line_size(window, region->start.row) == 0;
}

/// A delete, a change or a yank to a register that can only be read. Nothing is taken nor deleted,
/// and only a change goes on: it types before the text that stays.
static bool operators_refuse(
    bk_vim_window *window, bk_vim_operator op, const bk_vim_region *region, uint32_t reg) {
    BK_ASSERT(!bk_vim_register_is_writable(reg));
    BK_ASSERT(region->start.row <= region->end.row);
    bk_vim_place place = region->start;
    if (region->kind == BK_VIM_BLOCK) {
        place.column = bk_vim_column_byte(window, place.row, region->left, true);
    }
    window->cursor = bk_vim_byte_on_letter(window, place);
    if (op != BK_VIM_OP_CHANGE) return false;
    bk_vim_ring(window);
    bk_vim_change_begin(window);
    if (region->kind == BK_VIM_BLOCK) {
        const bool is_open = operators_change_block(window, region, reg);
        if (!is_open) bk_vim_change_end(window);
        return is_open;
    }
    bk_vim_insert_open(window, BK_VIM_INSERT_CHANGE, 1, false);
    return true;
}

/// Whether an operator has nothing to change and Vim keeps its line for `U` all the same. `D` and
/// `diw` do not.
static bool operators_keeps_line(
    const bk_vim_window *window, bk_vim_operator op, const bk_vim_region *region) {
    const bool is_case = op >= BK_VIM_OP_TILDE && op <= BK_VIM_OP_ROT13;
    const bool is_shift = op == BK_VIM_OP_LEFT || op == BK_VIM_OP_RIGHT;
    BK_ASSERT(op != BK_VIM_OP_NONE);
    if (op != BK_VIM_OP_DELETE && op != BK_VIM_OP_CHANGE && !is_case && !is_shift) return false;
    if (region->start.row != region->end.row) return false;
    if (region->kind == BK_VIM_LINES) {
        return op != BK_VIM_OP_DELETE && bk_vim_line_size(window, region->start.row) == 0;
    }
    if (region->kind != BK_VIM_CHARS) return false;
    uint32_t start = 0;
    uint32_t end = 0;
    bk_vim_region_bytes(window, region, &start, &end);
    BK_ASSERT(start <= end);
    return start == end && (op != BK_VIM_OP_DELETE || !region->is_inclusive);
}

bool bk_vim_operate(bk_vim_window *window, bk_vim_operator op, const bk_vim_region *region,
    uint32_t reg, uint32_t count) {
    BK_ASSERT(region->start.row <= region->end.row);
    const uint32_t first = region->start.row;
    const uint32_t last = region->end.row;
    const bool has_text = op == BK_VIM_OP_YANK || op == BK_VIM_OP_DELETE || op == BK_VIM_OP_CHANGE;
    if (has_text && reg != 0 && !bk_vim_register_is_writable(reg)) {
        return operators_refuse(window, op, region, reg);
    }
    if (op == BK_VIM_OP_YANK) return bk_vim_yank(window, region, reg);
    if (operators_keeps_line(window, op, region)) bk_vim_last_line_here(window, region->start);
    if (op == BK_VIM_OP_DELETE) {
        if (!operators_is_nothing(window, region)) return bk_vim_delete(window, region, reg);
        window->cursor = bk_vim_line_start(window, first);
        return true;
    }
    if (op == BK_VIM_OP_FORMAT) {
        if (!bk_vim_ask(window, BK_VIM_TEXT("format"), region, 0)) return false;
        window->cursor = bk_vim_byte_on_letter(
            window, (bk_vim_place){.row = first, .column = bk_vim_first_column(window, first)});
        window->wants_again = true;
        return true;
    }
    if (op == BK_VIM_OP_FILTER || op == BK_VIM_OP_MISSING) {
        return operators_without_edits(window, op, region);
    }
    operators_undo_there(window, region);
    if (op == BK_VIM_OP_CHANGE) {
        const bool is_changed = operators_change(window, region, reg);
        window->wants_again = true;
        return is_changed;
    }
    bk_vim_change_begin(window);
    bool is_done = false;
    if (op == BK_VIM_OP_LEFT || op == BK_VIM_OP_RIGHT) {
        is_done = operators_shift(window, region, op == BK_VIM_OP_LEFT, count);
    } else if (op == BK_VIM_OP_JOIN) {
        const uint32_t rows = last - first + 1U;
        is_done = bk_vim_join(window, first, rows < 2 ? 2 : rows, true);
    } else if (op == BK_VIM_OP_WRAP) {
        is_done = bk_vim_wrap(window, region);
    } else {
        BK_ASSERT(op >= BK_VIM_OP_TILDE);
        BK_ASSERT(op <= BK_VIM_OP_ROT13);
        bk_vim_change_around(window, first, last);
        is_done = operators_case_change(window, op, region);
    }
    bk_vim_change_end(window);
    window->wants_again = true;
    return is_done;
}

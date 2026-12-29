// The commands of `:` that change or show whole lines.
#define BLK_UNSTABLE
#include "base/assert.h"

#include "vim/edits.h"
#include "vim/events.h"
#include "vim/ex_parts.h"
#include "vim/insert.h"
#include "vim/jumps.h"
#include "vim/last_line.h"
#include "vim/letters.h"
#include "vim/line_marks.h"
#include "vim/lines.h"
#include "vim/operators.h"
#include "vim/registers.h"
#include "vim/scratch.h"
#include "vim/structs.h"

#include <stdbool.h>
#include <stddef.h>
#include <stdint.h>

/// `:d x 3`: the register, and then the count.
static bool ex_lines_read(bk_vim_window *window, const bk_vim_ex_command *command,
    bk_vim_ex_range *range, uint32_t *reg) {
    const bk_vim_text text = command->argument;
    const uint8_t first = text.size > 0 ? text.bytes[0] : 0;
    // One that can only be read is not of a command that writes it, so it is a letter too many.
    const bool has_register = first != 0 && !bk_vim_is_digit(first) &&
                              bk_vim_register_is_writable(first);
    BK_ASSERT(range != NULL);
    *range = command->range;
    *reg = has_register ? first : 0U;
    BK_ASSERT(range->first <= range->last);
    return bk_vim_ex_count(
        window, range, bk_vim_text_part(text, has_register ? 1U : 0U, text.size));
}

/// The edits that delete the next lines of a `:g`: one for the lines that are together. The last
/// line of the text takes the line break before it, as when it goes alone. False with `is_last` if
/// that line is none of them.
static bk_vim_edits ex_lines_deletes(
    bk_vim_window *window, const bk_vim_frame *frame, uint32_t *count, bool *is_last) {
    const uint32_t size = bk_vim_size(window);
    const uint32_t most = *count;
    bk_vim_edits edits = bk_vim_edits_open(window);
    BK_ASSERT(most > 0);
    BK_ASSERT(size > 0);
    *is_last = false;
    for (*count = 0; *count < most && !*is_last; *count += 1) {
        const uint32_t start = bk_vim_ex_global_line(frame, frame->line_at + *count);
        const uint32_t row = bk_vim_place_of(window, start).row;
        const uint32_t next = bk_vim_line_next(window, row);
        *is_last = bk_vim_line_end(window, row) == size;
        blk_edit *before = edits.count > 0 ? &edits.all[edits.count - 1U] : NULL;
        if (before != NULL && before->end == start) {
            before->end = next;
        } else {
            bk_vim_edits_add(&edits, start, next, (bk_vim_text){0});
        }
    }
    if (*is_last && edits.count > 0 && edits.all[edits.count - 1U].start > 0) {
        edits.all[edits.count - 1U].start -= 1U;
    }
    return edits;
}

/// The last row where the cursor may stay after a delete: of a `:g`, not the empty one of the end.
static uint32_t ex_lines_last(const bk_vim_window *window) {
    const bool keeps_end = bk_vim_ex_keeps_end(window);
    BK_ASSERT(window->buffer != NULL);
    BK_ASSERT(window->vim != NULL);
    return keeps_end ? bk_vim_row_last_written(window) : bk_vim_row_last(window);
}

/// Each delete goes to the register 1 and moves the ones before, so only the last ones stay.
#define REGISTERS_OF_LINES 9U

/// `:g/x/d`.
static bool ex_lines_delete_each(bk_vim_window *window, bk_vim_frame *frame) {
    uint32_t count = bk_vim_ex_lines_at_once(window, frame);
    bool is_last = false;
    const bk_vim_edits edits = ex_lines_deletes(window, frame, &count, &is_last);
    if (!bk_vim_edits_fit(window, &edits)) return false;
    BK_ASSERT(edits.count > 0);
    const uint32_t first = frame->line_at;
    const uint32_t kept = count < REGISTERS_OF_LINES ? count : REGISTERS_OF_LINES;
    for (uint32_t index = first + count - kept; index < first + count; index += 1) {
        const uint32_t row = bk_vim_place_of(window, bk_vim_ex_global_line(frame, index)).row;
        const bk_vim_region region = bk_vim_region_lines(row, row);
        if (!bk_vim_delete_keep(window, &region, 0)) return false;
    }
    const blk_edit *last = &edits.all[edits.count - 1U];
    const bool is_all = count ==
                        bk_vim_row_last(window) + 1U; // Not by bytes: a line may have none.
    const uint32_t place = bk_vim_edits_move(&edits, (uint32_t)last->start, false);
    bk_vim_marks_leave_each(window, frame, count);
    frame->line_at += count; // The edits move the lines that are left.
    bk_vim_change_at(window, place);
    if (!bk_vim_edits_apply(window, &edits)) return false;
    bk_vim_last_line_forget(window);
    if (is_all) window->buffer->version_emptied = bk_vim_version(window);
    const uint32_t most = ex_lines_last(window);
    const uint32_t there = is_last ? most : bk_vim_place_of(window, place).row;
    bk_vim_ex_go(window, there < most ? there : most);
    const uint32_t row = bk_vim_place_of(window, window->cursor).row;
    const uint32_t line = bk_vim_line_start(window, row);
    bk_vim_change_marks(window, line, line);
    BK_ASSERT(window->cursor <= bk_vim_size(window));
    return true;
}

static bool ex_lines_take(bk_vim_window *window, const bk_vim_ex_command *command) {
    bk_vim_ex_range range = {0};
    uint32_t reg = 0;
    BK_ASSERT(command->id == BK_VIM_EX_DELETE || command->id == BK_VIM_EX_YANK);
    if (command->global != NULL) return ex_lines_delete_each(window, command->global);
    if (!ex_lines_read(window, command, &range, &reg)) return false;
    const bk_vim_region region = bk_vim_region_lines(range.first, range.last);
    if (command->id == BK_VIM_EX_YANK) {
        const uint32_t cursor = window->cursor;
        const bool wants_again = window->wants_again;
        const bool is_done = bk_vim_yank(window, &region, reg);
        window->cursor = cursor;
        window->wants_again = wants_again; // `j` goes to the column of before, as after `:>`.
        return is_done;
    }
    // A line that goes away is no place to go back to.
    const uint32_t row = bk_vim_place_of(window, window->cursor).row;
    if (row < range.first || row > range.last) bk_vim_jump_add(window, window->cursor);
    if (!bk_vim_operate(window, BK_VIM_OP_DELETE, &region, reg, 1)) return false;
    const uint32_t most = ex_lines_last(window);
    bk_vim_ex_go(window, range.first < most ? range.first : most);
    bk_vim_insert_goes_on(window, window->cursor); // Not in the column that `dd` goes to.
    return true;
}

void bk_vim_ex_go_same(bk_vim_window *window, uint32_t row) {
    const uint32_t column = bk_vim_place_of(window, window->cursor).column;
    BK_ASSERT(row <= bk_vim_row_last(window));
    window->cursor = bk_vim_byte_on_letter(window, (bk_vim_place){.row = row, .column = column});
    window->wants_again = true;
    BK_ASSERT(window->cursor <= bk_vim_size(window));
}

static bool ex_lines_join(bk_vim_window *window, const bk_vim_ex_command *command) {
    const uint32_t last = bk_vim_ex_row_last(window, command->range.last);
    const bool has_count = command->argument.size > 0;
    bk_vim_ex_range range = command->range;
    if (!bk_vim_ex_count(window, &range, command->argument)) return false;
    uint32_t count = range.last - range.first + 1U;
    BK_ASSERT(range.last <= last);
    if (count == 1 && range.given < 2 && !has_count) count = 2;
    if (count > last - range.first + 1U) count = last - range.first + 1U;
    if (count < 2) { // The cursor only goes there.
        bk_vim_ex_go_same(window, range.first);
        return true;
    }
    if (!bk_vim_join(window, range.first, count, !command->has_bang)) return false;
    bk_vim_ex_go(window, range.first);
    BK_ASSERT(window->cursor <= bk_vim_size(window));
    return true;
}

/// Where `:m` and `:t` put the lines: after a row, or before the first one with -1.
static bool ex_lines_target(bk_vim_window *window, bk_vim_text argument, int64_t *row) {
    bk_vim_ex_reader reader = {.window = window, .text = argument};
    bool is_there = false;
    BK_ASSERT(row != NULL);
    const uint32_t now = bk_vim_place_of(window, window->cursor).row;
    if (!bk_vim_ex_address(&reader, now, row, &is_there)) return false;
    if (!is_there) {
        bk_vim_fail(window, BK_VIM_TEXT("E14: Invalid address"), (bk_vim_text){0});
        return false;
    }
    if (*row < -1 || *row > (int64_t)bk_vim_row_last(window)) {
        bk_vim_fail(window, BK_VIM_TEXT("E16: Invalid range"), (bk_vim_text){0});
        return false;
    }
    BK_ASSERT(reader.at <= argument.size);
    return bk_vim_ex_nothing(window, bk_vim_text_part(argument, reader.at, argument.size));
}

/// Some lines, with an end after each one, or before each one if they go after the last line.
static bk_vim_text ex_lines_text(
    const bk_vim_window *window, const bk_vim_ex_range *range, bool goes_last) {
    bk_vim_build build = bk_vim_build_open(&window->vim->scratch);
    BK_ASSERT(range->first <= range->last);
    BK_ASSERT(range->last <= bk_vim_row_last(window));
    if (goes_last) bk_vim_build_fill(&build, '\n', 1);
    bk_vim_build_add(&build, bk_vim_copy(window, bk_vim_line_start(window, range->first),
                                 bk_vim_line_end(window, range->last)));
    if (!goes_last) bk_vim_build_fill(&build, '\n', 1);
    return bk_vim_build_text(&build);
}

/// Where a line goes if it goes after a row.
static uint32_t ex_lines_place(const bk_vim_window *window, int64_t row) {
    BK_ASSERT(row >= -1);
    BK_ASSERT(row <= (int64_t)bk_vim_row_last(window));
    return row < 0 ? 0U : bk_vim_line_next(window, (uint32_t)row);
}

/// `beginline(BL_SOL)` in a row.
static void ex_lines_end(bk_vim_window *window, uint32_t row, uint32_t want) {
    const uint32_t last = bk_vim_row_last(window);
    const uint32_t there = row < last ? row : last;
    BK_ASSERT(there <= last);
    window->cursor = bk_vim_line_start(window, there) + bk_vim_line_column(window, there, want);
    if (window->vim->options.starts_line) window->wants_again = true;
    BK_ASSERT(window->cursor <= bk_vim_size(window));
}

/// `:g/x/t.`: each line goes once more after itself.
static bool ex_lines_copy_each(bk_vim_window *window, bk_vim_frame *frame) {
    const uint32_t most = frame->line_at + bk_vim_ex_lines_at_once(window, frame);
    bk_vim_scratch *scratch = &window->vim->scratch;
    bk_vim_edits edits = bk_vim_edits_open(window);
    edits.are_lines = true;
    uint32_t next = frame->line_at;
    bool is_last = false;
    window->cursor = bk_vim_ex_global_line(frame, next);
    const uint32_t want = bk_vim_want(window);
    for (; next < most; next += 1) {
        const uint32_t row = bk_vim_place_of(window, bk_vim_ex_global_line(frame, next)).row;
        const bk_vim_ex_range range = {.first = row, .last = row};
        is_last = row == bk_vim_row_last(window);
        const bk_vim_text text = ex_lines_text(window, &range, is_last);
        const uint32_t place = bk_vim_line_next(window, row);
        if (!scratch->is_full) bk_vim_edits_add(&edits, place, place, text);
        if (!scratch->is_full) continue;
        if (next == frame->line_at) return false;
        scratch->is_full = false; // This one starts the next time.
        is_last = false;
        break;
    }
    BK_ASSERT(edits.count == next - frame->line_at);
    edits.is_last_below = is_last;
    // Before the copy of the last line there is a line break.
    uint32_t copy = (uint32_t)edits.all[edits.count - 1U].start + (is_last ? 1U : 0U);
    for (uint32_t index = 0; index + 1U < edits.count; index += 1) {
        copy += (uint32_t)edits.all[index].text_bytes;
    }
    frame->line_at = next; // The edits move the lines that are left.
    bk_vim_change_at(window, copy);
    if (!bk_vim_edits_apply(window, &edits)) return false;
    bk_vim_last_line_forget(window);
    ex_lines_end(window, bk_vim_place_of(window, copy).row, want);
    BK_ASSERT(window->cursor <= bk_vim_size(window));
    return true;
}

static bool ex_lines_copy(bk_vim_window *window, const bk_vim_ex_command *command) {
    if (command->global != NULL) return ex_lines_copy_each(window, command->global);
    const uint32_t want = bk_vim_ex_want(window);
    const bk_vim_ex_range *range = &command->range;
    int64_t row = 0;
    if (!ex_lines_target(window, command->argument, &row)) return false;
    const uint32_t place = ex_lines_place(window, row);
    const bk_vim_text text = ex_lines_text(window, range, row == (int64_t)bk_vim_row_last(window));
    BK_ASSERT(range->first <= range->last);
    // After the last line there is a line break first.
    const bool is_last = row == (int64_t)bk_vim_row_last(window);
    bk_vim_change_at(window, place + (is_last ? 1U : 0U));
    if (!bk_vim_change_lines(window, place, text, is_last)) return false;
    bk_vim_last_line_forget(window);
    const uint32_t first = (uint32_t)(row + 1);
    const uint32_t last = first + (range->last - range->first);
    bk_vim_change_marks(window, bk_vim_line_start(window, first), bk_vim_line_start(window, last));
    ex_lines_end(window, last, want);
    BK_ASSERT(window->cursor <= bk_vim_size(window));
    return true;
}

/// Takes the lines of a range out, and writes them after a row that is not one of them.
static bool ex_lines_move_text(bk_vim_window *window, const bk_vim_ex_range *range, int64_t row) {
    const uint32_t last = bk_vim_row_last(window);
    const uint32_t place = ex_lines_place(window, row);
    const bk_vim_text text = ex_lines_text(window, range, row == (int64_t)last);
    uint32_t start = bk_vim_line_start(window, range->first);
    const uint32_t end = bk_vim_line_next(window, range->last);
    // With the last line goes the end of the one before.
    if (range->last == last && range->first > 0) start = bk_vim_line_end(window, range->first - 1U);
    const bool goes_up = place <= start;
    BK_ASSERT(goes_up || place >= end);
    bk_vim_edits edits = bk_vim_edits_open(window);
    edits.are_lines = true;
    if (goes_up) bk_vim_edits_add(&edits, place, place, text);
    bk_vim_edits_add(&edits, start, end, (bk_vim_text){0});
    if (!goes_up) bk_vim_edits_add(&edits, place, place, text);
    edits.is_last_below = row == (int64_t)last;
    BK_ASSERT(edits.count == 2 || window->vim->scratch.is_full);
    if (!bk_vim_edits_apply(window, &edits)) return false;
    bk_vim_last_line_forget(window);
    return true;
}

static bool ex_lines_move(bk_vim_window *window, const bk_vim_ex_command *command) {
    const uint32_t want = bk_vim_ex_want(window);
    const bk_vim_ex_range *range = &command->range;
    const uint32_t last = bk_vim_row_last(window);
    int64_t row = 0;
    if (!ex_lines_target(window, command->argument, &row)) return false;
    if (row >= (int64_t)range->first && row < (int64_t)range->last) {
        bk_vim_fail(window, BK_VIM_TEXT("E134: Cannot move a range of lines into itself"),
            (bk_vim_text){0});
        return false;
    }
    if (row == (int64_t)range->last || row == (int64_t)range->first - 1) {
        ex_lines_end(window, range->last, want); // They are there.
        return true;
    }
    // As if the last line had an end too, which is how the marks see it.
    const uint32_t size = bk_vim_size(window);
    const uint32_t first = bk_vim_line_start(window, range->first);
    const uint32_t bytes = bk_vim_line_end(window, range->last) + 1U - first;
    const bk_vim_lines_moved moved = {.start = first,
        .bytes = bytes,
        .to = row == (int64_t)last ? size + 1U : ex_lines_place(window, row)};
    bk_vim_followers followers = {0};
    if (!bk_vim_followers_find(window, &moved, &followers)) return false;
    bk_vim_change_begin(window);
    const bool is_first = !window->change_has_edits;
    const bool is_done = ex_lines_move_text(window, range, row);
    if (!is_done) {
        bk_vim_change_end(window);
        return false;
    }
    if (is_first) bk_vim_moved_keep(window, &moved);
    bk_vim_followers_go(window, &followers);
    const uint32_t lines = range->last - range->first + 1U;
    const bool goes_up = row < (int64_t)range->first;
    const uint32_t row_first = (uint32_t)(goes_up ? row + 1 : row + 1 - (int64_t)lines);
    const uint32_t row_last = row_first + lines - 1U;
    bk_vim_change_marks(
        window, bk_vim_line_start(window, row_first), bk_vim_line_start(window, row_last));
    // `. is in the first line that is another one.
    window->change_mark = bk_vim_line_start(window, goes_up ? row_first : range->first);
    bk_vim_change_end(window);
    ex_lines_end(window, row_last, want);
    BK_ASSERT(window->cursor <= bk_vim_size(window));
    return true;
}

/// Whether `:>` or `:<` does something in a line.
static bool ex_lines_moves(const bk_vim_window *window, uint32_t row, bool is_left) {
    BK_ASSERT(row <= bk_vim_row_last(window));
    BK_ASSERT(window->buffer != NULL);
    return is_left ? bk_vim_indent_in(window, row) > 0 : bk_vim_line_size(window, row) > 0;
}

/// `:>>` goes twice: one of the signs is the name, and the others are in the argument.
static bool ex_lines_shift(bk_vim_window *window, const bk_vim_ex_command *command) {
    const bool is_left = command->id == BK_VIM_EX_LEFT;
    const uint8_t sign = is_left ? '<' : '>';
    bk_vim_ex_range range = command->range;
    uint32_t more = 0;
    while (more < command->argument.size && command->argument.bytes[more] == sign) more += 1;
    const bk_vim_text rest = bk_vim_text_part(command->argument, more, command->argument.size);
    if (!bk_vim_ex_count(window, &range, rest)) return false;
    const bool wants_again = window->wants_again;
    const uint32_t want = bk_vim_want(window);
    // The column is the indentation of the last line that moves.
    uint32_t row = range.last;
    // The cursor of Vim goes over all of the lines, and an empty one has no column.
    bool has_empty = false;
    while (row > range.first && !ex_lines_moves(window, row, is_left)) {
        has_empty = has_empty || bk_vim_line_size(window, row) == 0;
        row -= 1;
    }
    const bool moves = ex_lines_moves(window, row, is_left);
    bk_vim_jump_add(window, window->cursor);
    if (!bk_vim_shift(window, range.first, range.last, is_left, more + 1U)) return false;
    const bk_vim_place end = {.row = range.last, .column = bk_vim_line_size(window, range.last)};
    bk_vim_change_marks(
        window, bk_vim_line_start(window, range.first), bk_vim_byte_on_letter(window, end));
    BK_ASSERT(range.last <= bk_vim_row_last(window));
    uint32_t column = 0;
    if (!has_empty) {
        column = moves ? bk_vim_first_letter(window, row)
                       : bk_vim_line_column(window, range.first, want);
    }
    window->cursor = bk_vim_byte_on_letter(
        window, (bk_vim_place){.row = range.last, .column = column});
    window->wants_again = wants_again; // `j` goes to the column of before.
    bk_vim_shift_say(window, range.last - range.first + 1U, is_left, more + 1U);
    BK_ASSERT(window->cursor <= bk_vim_size(window));
    return true;
}

/// `:p` and `:nu`.
static bool ex_lines_show(bk_vim_window *window, const bk_vim_ex_command *command) {
    bk_vim_ex_range own = command->range;
    const bk_vim_ex_range *range = &own;
    const uint32_t want = bk_vim_ex_want(window);
    if (!bk_vim_ex_count(window, &own, command->argument)) return false;
    bk_vim_build build = bk_vim_build_open(&window->vim->scratch);
    BK_ASSERT(range->last <= bk_vim_row_last(window));
    // The message has no room for more.
    for (uint32_t row = range->first; row <= range->last && build.size < BK_VIM_LINE_BYTES;
        row += 1) {
        if (row > range->first) bk_vim_build_fill(&build, '\n', 1);
        if (command->id == BK_VIM_EX_NUMBER) {
            const uint32_t number = row + 1U;
            bk_vim_build_fill(&build, ' ', number < 10U ? 2U : number < 100U ? 1U : 0U);
            bk_vim_build_number(&build, number, 10);
            bk_vim_build_fill(&build, ' ', 1);
        }
        bk_vim_build_add(&build, bk_vim_line_head(window, row));
    }
    bk_vim_ex_say(window, bk_vim_build_text(&build));
    const uint32_t before = window->cursor;
    const uint32_t mark = bk_vim_mark_place(window, &window->jump_mark);
    bk_vim_jump_add(window, before);
    window->cursor = bk_vim_line_start(window, range->last) +
                     bk_vim_line_column(window, range->last, want);
    bk_vim_jump_check(window, before, mark);
    BK_ASSERT(window->cursor <= bk_vim_size(window));
    return true;
}

bool bk_vim_ex_edit_lines(bk_vim_window *window, const bk_vim_ex_command *command) {
    const bk_vim_ex_id id = command->id;
    BK_ASSERT(id >= BK_VIM_EX_DELETE);
    BK_ASSERT(id < BK_VIM_EX_NO_HIGHLIGHT);
    if (id <= BK_VIM_EX_YANK) return ex_lines_take(window, command);
    if (id == BK_VIM_EX_JOIN) return ex_lines_join(window, command);
    if (id == BK_VIM_EX_MOVE) return ex_lines_move(window, command);
    if (id == BK_VIM_EX_COPY) return ex_lines_copy(window, command);
    if (id == BK_VIM_EX_RIGHT || id == BK_VIM_EX_LEFT) return ex_lines_shift(window, command);
    if (id == BK_VIM_EX_UNDO || id == BK_VIM_EX_REDO) {
        // Nobody can go to the number of a change.
        if (!bk_vim_ex_nothing(window, command->argument)) return false;
        return bk_vim_undo(window, 1, id == BK_VIM_EX_REDO, false);
    }
    if (id == BK_VIM_EX_EARLIER || id == BK_VIM_EX_LATER)
        return bk_vim_ex_undo_far(window, command);
    return ex_lines_show(window, command);
}

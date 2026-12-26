#define BLK_UNSTABLE
#include "vim/line_marks.h"

#include "base/assert.h"

#include "blinky.h"
#include "blinky_vim.h"
#include "vim/edits.h"
#include "vim/ex_parts.h"
#include "vim/lines.h"
#include "vim/structs.h"

#include <stdbool.h>
#include <stddef.h>
#include <stdint.h>

#define CHANGES_AT_ONCE 64U

/// The lines that a command takes out: some rows, or the next ones of a `:g`.
typedef struct line_marks_lines {
    uint32_t row_first;
    uint32_t row_last;
    const bk_vim_frame *frame; // NULL if they are rows.
    uint32_t count;
} line_marks_lines;

static bool line_marks_is_in(
    const bk_vim_window *window, const line_marks_lines *lines, uint32_t place) {
    const uint32_t row = bk_vim_place_of(window, place).row;
    if (lines->frame == NULL) return row >= lines->row_first && row <= lines->row_last;
    const uint32_t start = bk_vim_line_start(window, row);
    uint32_t low = lines->frame->line_at;
    uint32_t high = low + lines->count; // The first one that starts there or after is not after it.
    BK_ASSERT(high <= lines->frame->lines_count);
    while (low < high) {
        const uint32_t middle = low + ((high - low) / 2U);
        if (bk_vim_ex_global_line(lines->frame, middle) < start) {
            low = middle + 1U;
        } else {
            high = middle;
        }
    }
    BK_ASSERT(low <= lines->frame->line_at + lines->count);
    return low < lines->frame->line_at + lines->count &&
           bk_vim_ex_global_line(lines->frame, low) == start;
}

static void line_marks_look(
    bk_vim_window *window, const line_marks_lines *lines, bk_vim_mark *mark) {
    BK_ASSERT(window->buffer != NULL);
    BK_ASSERT(!mark->is_leaving);
    if (!mark->is_set) return;
    mark->is_leaving = line_marks_is_in(window, lines, bk_vim_mark_place(window, mark));
    if (mark->is_leaving) window->buffer->has_leaving = true;
}

static void line_marks_leave(bk_vim_window *window, const line_marks_lines *lines) {
    struct blk_vim *vim = window->vim;
    bk_vim_buffer *buffer = window->buffer;
    BK_ASSERT(!buffer->has_leaving);
    BK_ASSERT(window->change_depth > 0);
    for (uint32_t index = 0; index < BK_VIM_MARKS; index += 1) {
        line_marks_look(window, lines, &buffer->marks[index]);
    }
    line_marks_look(window, lines, &buffer->specials[BK_VIM_MARK_INSERT]);
    for (uint32_t index = 0; index < vim->windows_max; index += 1) {
        bk_vim_window *other = &vim->windows[index];
        if (other->buffer == buffer) line_marks_look(window, lines, &other->jump_mark);
    }
}

void bk_vim_marks_leave(bk_vim_window *window, uint32_t row_first, uint32_t row_last) {
    const line_marks_lines lines = {.row_first = row_first, .row_last = row_last};
    BK_ASSERT(row_first <= row_last);
    BK_ASSERT(row_last <= bk_vim_row_last(window));
    line_marks_leave(window, &lines);
}

void bk_vim_marks_leave_each(bk_vim_window *window, const bk_vim_frame *frame, uint32_t count) {
    const line_marks_lines lines = {.frame = frame, .count = count};
    BK_ASSERT(count > 0);
    BK_ASSERT(frame->line_at + count <= frame->lines_count);
    line_marks_leave(window, &lines);
}

static void line_marks_forget(const bk_vim_window *window, bk_vim_mark *mark, bool is_done) {
    BK_ASSERT(!mark->is_leaving || mark->is_set);
    if (mark->is_leaving && is_done) bk_vim_mark_clear(window, mark);
    mark->is_leaving = false;
    BK_ASSERT(!mark->is_leaving);
}

void bk_vim_marks_left(bk_vim_window *window, bool is_done) {
    struct blk_vim *vim = window->vim;
    bk_vim_buffer *buffer = window->buffer;
    BK_ASSERT(buffer != NULL);
    if (!buffer->has_leaving) return;
    buffer->has_leaving = false;
    for (uint32_t index = 0; index < BK_VIM_MARKS; index += 1) {
        line_marks_forget(window, &buffer->marks[index], is_done);
    }
    line_marks_forget(window, &buffer->specials[BK_VIM_MARK_INSERT], is_done);
    for (uint32_t index = 0; index < vim->windows_max; index += 1) {
        bk_vim_window *other = &vim->windows[index];
        if (other->buffer == buffer) line_marks_forget(window, &other->jump_mark, is_done);
    }
    BK_ASSERT(!buffer->has_leaving);
}

static uint32_t line_marks_content(const bk_vim_window *window) {
    blk_document_info info = {.size = sizeof(info)};
    const blk_result got = blk_document_info_get(window->buffer->document, &info);
    BK_ASSERT(got == BLK_OK);
    BK_ASSERT(info.version > 0 || info.can_undo == 0);
    return info.content;
}

bk_vim_undo_marks bk_vim_marks_now(const bk_vim_window *window) {
    bk_vim_undo_marks marks = {.content = line_marks_content(window)};
    BK_ASSERT(window->buffer != NULL);
    for (uint32_t index = 0; index < BK_VIM_MARKS; index += 1) {
        marks.places[index] = bk_vim_mark_place(window, &window->buffer->marks[index]);
        marks.stamps[index] = window->buffer->mark_stamps[index];
    }
    BK_ASSERT(marks.tag == 0);
    return marks;
}

void bk_vim_marks_keep(const bk_vim_window *window, const bk_vim_undo_marks *marks) {
    const uint32_t tag = window->change_tag;
    BK_ASSERT(tag >= BLK_VIM_TAG_FIRST);
    bk_vim_undo_marks *kept = &window->buffer->undo_marks[tag % BK_VIM_UNDO_MARKS];
    *kept = *marks;
    kept->tag = tag;
    BK_ASSERT(kept->tag != 0);
}

void bk_vim_marks_undo_open(const bk_vim_window *window, bk_vim_marks_undo *undo) {
    *undo = (bk_vim_marks_undo){.before = bk_vim_marks_now(window)};
    BK_ASSERT(!undo->has_any);
    for (uint32_t index = 0; index < BK_VIM_MARKS; index += 1) {
        const uint32_t place = undo->before.places[index];
        if (place == BK_VIM_NOWHERE) continue;
        const uint32_t row = bk_vim_place_of(window, place).row;
        undo->lines[index] = (bk_vim_mark_line){.row = row,
            .start = bk_vim_line_start(window, row),
            .end = bk_vim_line_end(window, row),
            .is_known = true};
        undo->lines[index].column = place - undo->lines[index].start;
        BK_ASSERT(undo->lines[index].start <= undo->lines[index].end);
        undo->has_any = true;
    }
}

/// Whether a change takes a line out and puts nothing there. A line that it joins with another one
/// is gone too, as Vim sees it.
static bool line_marks_is_out(const bk_vim_mark_line *line, const blk_change *change) {
    const int64_t first = (int64_t)change->start.line;
    const int64_t last = (int64_t)change->end_old.line;
    BK_ASSERT(first <= last);
    BK_ASSERT(line->start <= line->end);
    if (change->end_new.byte != change->start.byte || first == last) return false;
    if (line->row == first) return line->start == (int64_t)change->start.byte;
    if (line->row == last) return line->end == (int64_t)change->end_old.byte;
    return line->row > first && line->row < last;
}

static void line_marks_line_goes(bk_vim_mark_line *line, const blk_change *change) {
    const int64_t bytes = (int64_t)change->end_new.byte - (int64_t)change->end_old.byte;
    const int64_t rows = (int64_t)change->end_new.line - (int64_t)change->end_old.line;
    BK_ASSERT(change->start.byte <= change->end_old.byte);
    if (!line->is_known || line->is_gone) return;
    line->is_gone = line_marks_is_out(line, change);
    if (line->is_gone || (int64_t)change->start.byte > line->end) return;
    const bool is_inside = change->start.line == change->end_old.line &&
                           change->start.line == change->end_new.line;
    const int64_t end = (int64_t)change->end_old.byte;
    if (end < line->start || (end == line->start && !is_inside)) {
        line->start += bytes;
        line->end += bytes;
        line->row += rows;
        BK_ASSERT(line->start >= 0);
        return;
    }
    if (!is_inside && (int64_t)change->start.byte == line->end) return; // The lines after it.
    line->is_known = is_inside;
    line->end += is_inside ? bytes : 0;
}

/// The lines go through what the last undo or redo changed.
static void line_marks_lines_go(const bk_vim_window *window, bk_vim_marks_undo *undo) {
    blk_change changes[CHANGES_AT_ONCE];
    uint32_t first = 0;
    uint32_t count = 1;
    BK_ASSERT(undo->has_any);
    while (first < count) {
        count = blk_document_changes_from(
            window->buffer->document, first, changes, CHANGES_AT_ONCE);
        const uint32_t here = count - first < CHANGES_AT_ONCE ? count - first : CHANGES_AT_ONCE;
        if (here == 0) break;
        for (uint32_t mark = 0; mark < BK_VIM_MARKS; mark += 1) {
            for (uint32_t index = 0; index < here && undo->lines[mark].is_known; index += 1) {
                line_marks_line_goes(&undo->lines[mark], &changes[index]);
            }
        }
        first += here;
    }
    BK_ASSERT(first <= count);
}

/// An anchor stays before the lines that come back where it is, and a mark goes with its line.
static void line_marks_go_with(
    const bk_vim_window *window, bk_vim_mark *mark, const bk_vim_mark_line *line) {
    if (!mark->is_set || line->is_gone || !line->is_known) return;
    BK_ASSERT(line->start >= 0);
    BK_ASSERT(line->start <= (int64_t)bk_vim_size(window));
    const uint32_t start = (uint32_t)line->start;
    if (bk_vim_place_of(window, start).column > 0) return; // It is not a line any more.
    if (bk_vim_mark_place(window, mark) >= start) return;
    bk_vim_mark_set(window, mark, start + (uint32_t)line->column);
}

/// The marks as they were on the other side of the step. One that somebody set since then is
/// another one: it goes away with its line, and only then the one of before comes back.
static void line_marks_give_back(
    const bk_vim_window *window, const bk_vim_undo_marks *kept, const bk_vim_marks_undo *undo) {
    BK_ASSERT(kept->tag != 0);
    BK_ASSERT(undo->before.tag == 0);
    for (uint32_t index = 0; index < BK_VIM_MARKS; index += 1) {
        bk_vim_mark *mark = &window->buffer->marks[index];
        const uint32_t place = kept->places[index];
        const bool is_same = window->buffer->mark_stamps[index] == kept->stamps[index];
        const bool goes = is_same ? place == BK_VIM_NOWHERE : undo->lines[index].is_gone;
        if (goes) bk_vim_mark_clear(window, mark);
        if (place == BK_VIM_NOWHERE || (mark->is_set && !is_same)) continue;
        if (bk_vim_mark_place(window, mark) != place) bk_vim_mark_set(window, mark, place);
    }
}

void bk_vim_marks_undo_done(bk_vim_window *window, bk_vim_marks_undo *undo, uint32_t tag) {
    bk_vim_undo_marks *kept = &window->buffer->undo_marks[tag % BK_VIM_UNDO_MARKS];
    BK_ASSERT(undo->before.tag == 0);
    if (undo->has_any) line_marks_lines_go(window, undo);
    for (uint32_t index = 0; index < BK_VIM_MARKS; index += 1) {
        line_marks_go_with(window, &window->buffer->marks[index], &undo->lines[index]);
    }
    if (tag < BLK_VIM_TAG_FIRST) return; // It is a step of the app.
    if (kept->tag == tag && kept->content == line_marks_content(window)) {
        line_marks_give_back(window, kept, undo);
    }
    *kept = undo->before;
    kept->tag = tag;
    BK_ASSERT(kept->tag >= BLK_VIM_TAG_FIRST);
}

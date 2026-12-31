#define BLK_UNSTABLE
#include "vim/line_marks.h"

#include "base/assert.h"

#include "blinky.h"
#include "blinky_vim.h"
#include "vim/edits.h"
#include "vim/ex_parts.h"
#include "vim/lines.h"
#include "vim/scratch.h"
#include "vim/structs.h"
#include "vim/visual.h"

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

/// One of `A` to `Z`, or an end of the last area, does not go away with its line. It stays in its
/// column, in the line that comes to be there.
static void line_marks_look_far(
    bk_vim_window *window, const line_marks_lines *lines, bk_vim_mark *mark) {
    line_marks_look(window, lines, mark);
    if (!mark->is_leaving) return;
    BK_ASSERT(mark->is_set);
    mark->over += bk_vim_place_of(window, bk_vim_mark_place(window, mark)).column;
}

static void line_marks_stay(const bk_vim_window *window, bk_vim_mark *mark, bool is_done) {
    if (!mark->is_leaving) return;
    BK_ASSERT(mark->is_set);
    const bk_vim_place at = bk_vim_place_of(window, bk_vim_mark_place(window, mark));
    mark->is_leaving = false;
    if (is_done) {
        bk_vim_mark_to_column(window, mark, at.row, mark->over);
    } else {
        BK_ASSERT(mark->over >= at.column);
        mark->over -= at.column;
    }
}

static void line_marks_leave(bk_vim_window *window, const line_marks_lines *lines) {
    struct blk_vim *vim = window->vim;
    bk_vim_buffer *buffer = window->buffer;
    BK_ASSERT(!buffer->has_leaving);
    BK_ASSERT(window->change_depth > 0);
    for (uint32_t index = 0; index < BK_VIM_MARKS; index += 1) {
        if (index < BK_VIM_MARKS_SMALL) line_marks_look(window, lines, &buffer->marks[index]);
        if (index >= BK_VIM_MARKS_SMALL) line_marks_look_far(window, lines, &buffer->marks[index]);
    }
    line_marks_look(window, lines, &buffer->specials[BK_VIM_MARK_INSERT]);
    line_marks_look_far(window, lines, &buffer->specials[BK_VIM_MARK_VISUAL_START]);
    line_marks_look_far(window, lines, &buffer->specials[BK_VIM_MARK_VISUAL_END]);
    for (uint32_t index = 0; index < vim->windows_max; index += 1) {
        bk_vim_window *other = &vim->windows[index];
        if (other->buffer != buffer) continue;
        line_marks_look(window, lines, &other->jump_mark);
        line_marks_look(window, lines, &other->jump_mark_before);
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
        if (index >= BK_VIM_MARKS_SMALL) line_marks_stay(window, &buffer->marks[index], is_done);
        line_marks_forget(window, &buffer->marks[index], is_done);
    }
    line_marks_forget(window, &buffer->specials[BK_VIM_MARK_INSERT], is_done);
    line_marks_stay(window, &buffer->specials[BK_VIM_MARK_VISUAL_START], is_done);
    line_marks_stay(window, &buffer->specials[BK_VIM_MARK_VISUAL_END], is_done);
    for (uint32_t index = 0; index < vim->windows_max; index += 1) {
        bk_vim_window *other = &vim->windows[index];
        if (other->buffer != buffer) continue;
        line_marks_forget(window, &other->jump_mark, is_done);
        line_marks_forget(window, &other->jump_mark_before, is_done);
    }
    BK_ASSERT(!buffer->has_leaving);
}

static blk_document_info line_marks_info(const bk_vim_window *window) {
    blk_document_info info = {.size = sizeof(info)};
    const blk_result got = blk_document_info_get(window->buffer->document, &info);
    BK_ASSERT(got == BLK_OK);
    BK_ASSERT(info.version > 0 || info.can_undo == 0);
    return info;
}

bk_vim_undo_marks bk_vim_marks_now(const bk_vim_window *window) {
    const blk_document_info info = line_marks_info(window);
    bk_vim_undo_marks marks = {.content = info.content, .version = info.version};
    BK_ASSERT(window->buffer != NULL);
    for (uint32_t index = 0; index < BK_VIM_MARKS; index += 1) {
        marks.places[index] = bk_vim_mark_place(window, &window->buffer->marks[index]);
        marks.stamps[index] = window->buffer->mark_stamps[index];
    }
    marks.visual.is_set = bk_vim_visual_last(window, &marks.visual);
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

static bk_vim_mark_line line_marks_line_of(const bk_vim_window *window, const bk_vim_mark *mark) {
    const uint32_t place = bk_vim_mark_place(window, mark);
    const bk_vim_place at = bk_vim_place_of(window, place);
    BK_ASSERT(mark->is_set);
    BK_ASSERT(place >= at.column);
    return (bk_vim_mark_line){.row = at.row,
        .start = place - at.column,
        .end = bk_vim_line_end(window, at.row),
        .column = (int64_t)at.column + mark->over,
        .is_known = true};
}

/// Also one in the first column: with little room the document takes the text of a step out and
/// then puts the other one there, and an anchor would stay before it.
static void line_marks_add(const bk_vim_window *window, bk_vim_marks_undo *undo, bk_vim_mark *mark,
    bk_vim_mark_lost lost) {
    BK_ASSERT(undo->others != NULL);
    if (!mark->is_set) return;
    undo->others[undo->others_count] = (bk_vim_mark_other){
        .mark = mark, .lost = lost, .line = line_marks_line_of(window, mark)};
    undo->others_count += 1;
    undo->has_any = true;
    BK_ASSERT(undo->others_count > 0);
}

static void line_marks_others(bk_vim_window *window, bk_vim_marks_undo *undo) {
    struct blk_vim *vim = window->vim;
    bk_vim_buffer *buffer = window->buffer;
    uint64_t most = BK_VIM_MARK_SPECIALS;
    BK_ASSERT(buffer->windows > 0);
    BK_ASSERT(undo->others_count == 0);
    if (vim->scratch.is_full) return;
    most += (uint64_t)buffer->windows * (BK_VIM_JUMPS_MAX + 2U);
    most += buffer->changes_count;
    undo->others = bk_vim_scratch_take(&vim->scratch, most * sizeof(bk_vim_mark_other));
    if (undo->others == NULL) {
        vim->scratch.is_full = false; // The step goes without them.
        return;
    }
    for (uint32_t index = 0; index < BK_VIM_MARK_SPECIALS; index += 1) {
        if (!bk_vim_special_keeps_column(index)) continue;
        line_marks_add(window, undo, &buffer->specials[index],
            index == BK_VIM_MARK_INSERT ? BK_VIM_MARK_LEAVES : BK_VIM_MARK_WITH_TEXT);
    }
    for (uint32_t index = 0; index < buffer->changes_count; index += 1) {
        line_marks_add(window, undo, &buffer->changes[index], BK_VIM_MARK_WITH_TEXT);
    }
    for (uint32_t at = 0; at < vim->windows_max; at += 1) {
        bk_vim_window *other = &vim->windows[at];
        if (other->buffer != buffer) continue;
        for (uint32_t index = 0; index < other->jumps_count; index += 1) {
            line_marks_add(window, undo, &other->jumps[index], BK_VIM_MARK_STAYS);
        }
        line_marks_add(window, undo, &other->jump_mark, BK_VIM_MARK_LEAVES);
        line_marks_add(window, undo, &other->jump_mark_before, BK_VIM_MARK_LEAVES);
    }
    BK_ASSERT(undo->others_count <= most);
}

void bk_vim_marks_undo_open(bk_vim_window *window, bk_vim_marks_undo *undo) {
    *undo = (bk_vim_marks_undo){.before = bk_vim_marks_now(window)};
    BK_ASSERT(!undo->has_any);
    for (uint32_t index = 0; index < BK_VIM_MARKS; index += 1) {
        const bk_vim_mark *mark = &window->buffer->marks[index];
        if (!mark->is_set) continue;
        undo->lines[index] = line_marks_line_of(window, mark);
        BK_ASSERT(undo->lines[index].start <= undo->lines[index].end);
        undo->has_any = true;
    }
    line_marks_others(window, undo);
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
    const bool is_after = line->row > (int64_t)change->start.line;
    if (is_after && rows != 0 && line->start < (int64_t)change->end_old.byte) line->is_taken = true;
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
    // One that was joined with the line before is not a line, and its start may go with a change.
    line->is_known = is_inside && (int64_t)change->start.byte >= line->start;
    if (!line->is_known) return;
    if (line->end < end) line->end = end; // The next one was joined with it, and is in it now.
    line->end += bytes;
    BK_ASSERT(line->start <= line->end);
}

/// Some changes, one after another, and what all of them do to a line that is after them.
typedef struct line_marks_changes {
    blk_change all[CHANGES_AT_ONCE];
    uint32_t count;
    int64_t first; // The first byte that any of them changes, wherever it is when it does.
    int64_t last;  // No line that starts after it has a change, whichever came before.
    int64_t bytes;
    int64_t rows;
} line_marks_changes;

static void line_marks_sum(line_marks_changes *changes) {
    int64_t moved = 0;
    changes->first = INT64_MAX;
    changes->last = 0;
    changes->bytes = 0;
    changes->rows = 0;
    BK_ASSERT(changes->count > 0);
    BK_ASSERT(changes->count <= CHANGES_AT_ONCE);
    for (uint32_t index = 0; index < changes->count; index += 1) {
        const blk_change *change = &changes->all[index];
        const int64_t start = (int64_t)change->start.byte;
        const int64_t end = (int64_t)change->end_old.byte;
        const int64_t bytes = (int64_t)change->end_new.byte - end;
        if (start < changes->first) changes->first = start;
        if (end > changes->last) changes->last = end;
        changes->bytes += bytes;
        changes->rows += (int64_t)change->end_new.line - (int64_t)change->end_old.line;
        moved += bytes < 0 ? -bytes : bytes;
    }
    changes->last += moved;
}

/// Most lines are before all of the changes, or after them.
static void line_marks_go(bk_vim_mark_line *line, const line_marks_changes *changes) {
    BK_ASSERT(changes->count > 0);
    BK_ASSERT(line->start <= line->end);
    if (!line->is_known || line->is_gone || line->end < changes->first) return;
    if (line->start > changes->last) {
        line->start += changes->bytes;
        line->end += changes->bytes;
        line->row += changes->rows;
        return;
    }
    for (uint32_t index = 0; index < changes->count && line->is_known; index += 1) {
        line_marks_line_goes(line, &changes->all[index]);
    }
}

/// The lines go through what the last undo or redo changed.
static void line_marks_lines_go(const bk_vim_window *window, bk_vim_marks_undo *undo) {
    line_marks_changes changes = {.count = 0};
    uint32_t first = 0;
    uint32_t count = 1;
    BK_ASSERT(undo->has_any);
    while (first < count) {
        count = blk_document_changes_from(
            window->buffer->document, first, changes.all, CHANGES_AT_ONCE);
        changes.count = count - first < CHANGES_AT_ONCE ? count - first : CHANGES_AT_ONCE;
        if (changes.count == 0) break;
        line_marks_sum(&changes);
        for (uint32_t mark = 0; mark < BK_VIM_MARKS; mark += 1) {
            line_marks_go(&undo->lines[mark], &changes);
        }
        for (uint32_t other = 0; other < undo->others_count; other += 1) {
            line_marks_go(&undo->others[other].line, &changes);
        }
        first += changes.count;
    }
    BK_ASSERT(first <= count);
}

/// An anchor stays before the lines that come back where it is, and goes with the letters that
/// change before it. A mark stays in its column of its line.
static void line_marks_go_with(
    const bk_vim_window *window, bk_vim_mark *mark, const bk_vim_mark_line *line) {
    if (!mark->is_set || line->is_gone || !line->is_known) return;
    BK_ASSERT(line->start >= 0);
    BK_ASSERT(line->start <= (int64_t)bk_vim_size(window));
    const bk_vim_place start = bk_vim_place_of(window, (uint32_t)line->start);
    if (start.column > 0) return; // It is not a line any more.
    bk_vim_mark_to_column(window, mark, start.row, (uint32_t)line->column);
}

/// The step took its line away.
static void line_marks_lose(const bk_vim_window *window, const bk_vim_mark_other *other) {
    const uint32_t last = bk_vim_row_last(window);
    BK_ASSERT(other->line.is_gone || other->line.is_taken);
    BK_ASSERT(other->line.row >= 0);
    if (other->lost == BK_VIM_MARK_LEAVES) bk_vim_mark_clear(window, other->mark);
    if (other->lost != BK_VIM_MARK_STAYS || !other->mark->is_set) return;
    const uint32_t row = other->line.row < last ? (uint32_t)other->line.row : last;
    bk_vim_mark_to_column(window, other->mark, row, (uint32_t)other->line.column);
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
        if (index >= BK_VIM_MARKS_SMALL && !is_same) continue; // It may be in another document now.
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
    for (uint32_t index = 0; index < undo->others_count; index += 1) {
        const bk_vim_mark_other *other = &undo->others[index];
        line_marks_go_with(window, other->mark, &other->line);
        if (other->line.is_gone || other->line.is_taken) line_marks_lose(window, other);
    }
    if (tag < BLK_VIM_TAG_FIRST) return; // It is a step of the app.
    const blk_document_info info = line_marks_info(window);
    const bool is_near = info.version - kept->version <= UINT32_MAX;
    if (kept->tag == tag && kept->content == info.content && is_near) {
        line_marks_give_back(window, kept, undo);
        // The area changes places with the one of now, whoever set it. If there was none before the
        // step, the one of now stays, and the step goes on without one.
        undo->area = kept->visual;
        if (!kept->visual.is_set) undo->before.visual.is_set = false;
    }
    *kept = undo->before;
    kept->tag = tag;
    BK_ASSERT(kept->tag >= BLK_VIM_TAG_FIRST);
}

void bk_vim_marks_undo_area(bk_vim_window *window, const bk_vim_marks_undo *undo) {
    if (!undo->area.is_set) return;
    BK_ASSERT(undo->area.start <= bk_vim_size(window));
    BK_ASSERT(undo->area.end <= bk_vim_size(window));
    bk_vim_visual_keep(window, &undo->area);
}

#define BLK_UNSTABLE
#include "vim/edits.h"

#include "base/assert.h"
#include "base/seen.h"

#include "blinky.h"
#include "blinky_vim.h"
#include "vim/changes.h"
#include "vim/follow.h"
#include "vim/insert.h"
#include "vim/insert_parts.h"
#include "vim/last_line.h"
#include "vim/line_marks.h"
#include "vim/lines.h"
#include "vim/room.h"
#include "vim/run.h"
#include "vim/scratch.h"
#include "vim/structs.h"

#include <stdbool.h>
#include <stddef.h>
#include <stdint.h>

#define ROOM_FIRST 4U

bk_vim_edits bk_vim_edits_open(const bk_vim_window *window) {
    BK_ASSERT(window->vim != NULL);
    BK_ASSERT(window->buffer != NULL);
    return (bk_vim_edits){.scratch = &window->vim->scratch};
}

bk_vim_edits bk_vim_edits_open_rows(const bk_vim_window *window, uint32_t first, uint32_t last) {
    bk_vim_edits edits = bk_vim_edits_open(window);
    BK_ASSERT(first <= last);
    if (first < last) edits.line = BK_VIM_EDITS_OF_NONE;
    BK_ASSERT(edits.count == 0);
    return edits;
}

void bk_vim_edits_add(bk_vim_edits *edits, uint32_t start, uint32_t end, bk_vim_text text) {
    BK_ASSERT(start <= end);
    BK_ASSERT(edits->count == 0 || edits->all[edits->count - 1U].end <= start);
    if (edits->count == edits->room) {
        uint32_t room = edits->room == 0 ? ROOM_FIRST : edits->room * 2U;
        // The last time it takes what there is.
        const uint32_t most = bk_vim_scratch_most(edits->scratch, edits->all,
                                  edits->room * (uint32_t)sizeof(blk_edit)) /
                              (uint32_t)sizeof(blk_edit);
        if (most < room && most > edits->room) room = most;
        blk_edit *all = bk_vim_scratch_grow(edits->scratch, edits->all,
            edits->room * (uint32_t)sizeof(blk_edit), (uint64_t)room * sizeof(blk_edit));
        if (all == NULL) return;
        edits->all = all;
        edits->room = room;
    }
    edits->all[edits->count] = (blk_edit){
        .start = start, .end = end, .text = text.bytes, .text_bytes = text.size};
    edits->count += 1;
}

uint64_t bk_vim_version(const bk_vim_window *window) {
    blk_document_info info = {.size = sizeof(info)};
    const blk_result got = blk_document_info_get(window->buffer->document, &info);
    BK_ASSERT(got == BLK_OK);
    BK_ASSERT(info.version > 0 || info.can_undo == 0);
    return info.version;
}

void bk_vim_lines_none_set(bk_vim_buffer *buffer) {
    blk_document_info info = {.size = sizeof(info)};
    const blk_result got = blk_document_info_get(buffer->document, &info);
    BK_ASSERT(got == BLK_OK);
    BK_ASSERT(blk_text_end(blk_document_text(buffer->document)).byte == 0);
    buffer->version_emptied = info.version;
    buffer->content_emptied = info.content;
}

bool bk_vim_lines_none(const bk_vim_window *window) {
    const bk_vim_buffer *buffer = window->buffer;
    if (buffer->version_emptied == UINT64_MAX) return false;
    blk_document_info info = {.size = sizeof(info)};
    const blk_result got = blk_document_info_get(buffer->document, &info);
    BK_ASSERT(got == BLK_OK);
    // The numbers of the content start again after so many changes.
    const bool is_near = info.version - buffer->version_emptied <= UINT32_MAX;
    const bool has_none = is_near && info.content == buffer->content_emptied;
    BK_ASSERT(!has_none || bk_vim_size(window) == 0);
    return has_none;
}

uint32_t bk_vim_edits_move(const bk_vim_edits *edits, uint32_t place, bool goes_after) {
    int64_t moved = 0;
    for (uint32_t index = 0; index < edits->count; index += 1) {
        const blk_edit *edit = &edits->all[index];
        if (edit->start > place || (edit->start == place && edit->end > place)) break;
        if (edit->end > place || (edit->end == place && edit->start == place && !goes_after)) {
            // Inside of what went away, or where something was inserted.
            const int64_t start = (int64_t)edit->start + moved;
            BK_ASSERT(start >= 0);
            return (uint32_t)(edit->end > place && goes_after ? start + (int64_t)edit->text_bytes
                                                              : start);
        }
        moved += (int64_t)edit->text_bytes - (int64_t)(edit->end - edit->start);
    }
    BK_ASSERT((int64_t)place + moved >= 0);
    return (uint32_t)((int64_t)place + moved);
}

/// Whether an edit puts whole lines before the one that starts in a place, which goes down.
static bool edits_is_above(const bk_vim_edits *edits, const blk_edit *edit, uint64_t line) {
    BK_ASSERT(edits->count > 0);
    BK_ASSERT(edit->start <= edit->end);
    if (!edits->are_lines || edit->text_bytes == 0) return false;
    if (edit->start != line || edit->end != line) return false;
    if (edits->is_last_below && edit == &edits->all[edits->count - 1U]) return false;
    return edit->text[edit->text_bytes - 1U] == '\n';
}

/// Whether an edit takes a line out, or joins it with the one before. The text is as it was.
static bool edits_drops(
    const bk_vim_window *window, const bk_vim_edits *edits, const blk_edit *edit, uint32_t line) {
    BK_ASSERT(edit->start <= edit->end);
    BK_ASSERT(line <= bk_vim_size(window));
    if (edit->start > line || edit->end < line || edit->start == edit->end) return false;
    if (edit->start < line && edit->end > line) return true;
    // What `:s` puts in may have line breaks, but the line where the match ends is gone.
    if (edits->are_replaced) return edit->start < line;
    const bk_vim_text text = {.bytes = edit->text, .size = (uint32_t)edit->text_bytes};
    const uint32_t row = bk_vim_place_of(window, line).row;
    if (edit->start == line) {
        if (edits->are_joins) return false; // It is empty, and the next one comes to it.
        // To take out the last lines, the break before them goes. So an empty one before stays.
        const bool is_to_end = edit->end == bk_vim_size(window);
        if (is_to_end && row > 0 && bk_vim_line_size(window, row) == 0) return false;
        const uint32_t row_end = bk_vim_place_of(window, (uint32_t)edit->end).row;
        return row_end - row > bk_vim_text_count(text, '\n');
    }
    const bool has_break = text.size > 0 && text.bytes[text.size - 1U] == '\n';
    return !has_break &&
           (edits->are_joins || bk_vim_place_of(window, (uint32_t)edit->start).column > 0);
}

/// Where a line of a `:g` starts now.
static uint64_t edits_line_of(const bk_vim_frame *frame, uint32_t index) {
    BK_ASSERT(index < frame->lines_count);
    BK_ASSERT((int64_t)frame->lines[index] + frame->moved >= 0);
    return (uint64_t)((int64_t)frame->lines[index] + frame->moved);
}

/// The first line of a `:g`, from one on, that does not start before a place.
static uint32_t edits_line_from(const bk_vim_frame *frame, uint32_t index, uint64_t place) {
    uint32_t end = frame->lines_count;
    BK_ASSERT(index <= end);
    while (index < end) {
        const uint32_t middle = index + ((end - index) / 2U);
        if (edits_line_of(frame, middle) < place) {
            index = middle + 1U;
        } else {
            end = middle;
        }
    }
    return index;
}

/// Leaves out the lines that are BK_VIM_NOWHERE, all of them between two. The ones before or the
/// ones after move, whichever are less: there may be as many commands as lines.
static void edits_close_gaps(bk_vim_frame *frame, uint32_t first, uint32_t end) {
    BK_ASSERT(first < end);
    BK_ASSERT(end <= frame->lines_count);
    if (first - frame->line_at < frame->lines_count - end) {
        uint32_t kept = end;
        for (uint32_t index = end; index > frame->line_at; index -= 1) {
            if (frame->lines[index - 1U] == BK_VIM_NOWHERE) continue;
            kept -= 1;
            frame->lines[kept] = frame->lines[index - 1U];
        }
        frame->line_at = kept;
        return;
    }
    uint32_t kept = first;
    for (uint32_t index = first; index < frame->lines_count; index += 1) {
        if (frame->lines[index] == BK_VIM_NOWHERE) continue;
        frame->lines[kept] = frame->lines[index];
        kept += 1;
    }
    frame->lines_count = kept;
}

/// The lines that go away are no more of the `:g` that would go to them. It is called before the
/// edits are done.
static void edits_drop_lines(
    const bk_vim_window *window, bk_vim_frame *frame, const bk_vim_edits *edits) {
    uint32_t first = BK_VIM_NOWHERE;
    uint32_t end = 0; // After the last one that goes away.
    uint32_t index = frame->line_at;
    BK_ASSERT(frame->kind == BK_VIM_FRAME_GLOBAL);
    BK_ASSERT(index <= frame->lines_count);
    for (uint32_t edit = 0; edit < edits->count; edit += 1) {
        const blk_edit *one = &edits->all[edit];
        if (one->start == one->end) continue;
        index = edits_line_from(frame, index, one->start);
        while (index < frame->lines_count && edits_line_of(frame, index) <= one->end) {
            const uint32_t line = (uint32_t)edits_line_of(frame, index);
            const bool is_dropped = edits_drops(window, edits, one, line);
            // The next edit may start where this one ends, and take that line out.
            if (!is_dropped && line == one->end) break;
            if (is_dropped) {
                frame->lines[index] = BK_VIM_NOWHERE;
                if (first == BK_VIM_NOWHERE) first = index;
                end = index + 1U;
            }
            index += 1;
        }
    }
    if (first != BK_VIM_NOWHERE) edits_close_gaps(frame, first, end);
}

/// Where a line that stays starts after the edits. What is inserted before it as whole lines moves
/// it, and the rest goes in it.
static uint32_t edits_move_line(const bk_vim_edits *edits, uint32_t line) {
    bool goes_after = false;
    BK_ASSERT(edits->count > 0);
    for (uint32_t index = 0; index < edits->count; index += 1) {
        const blk_edit *edit = &edits->all[index];
        if (edit->start > line) break;
        BK_ASSERT(edit->start <= edit->end);
        if (edits_is_above(edits, edit, line)) goes_after = true;
    }
    return bk_vim_edits_move(edits, line, goes_after);
}

/// The lines that a `:g` or a `:normal` still has to go to. Most edits are before all of them, or
/// after them, and then it is one sum for all.
static void edits_move_frame(bk_vim_frame *frame, const bk_vim_edits *edits) {
    BK_ASSERT(frame->line_at <= frame->lines_count);
    if (frame->line_at == frame->lines_count || edits->count == 0) return;
    const int64_t next = (int64_t)frame->lines[frame->line_at] + frame->moved;
    const int64_t last = (int64_t)frame->lines[frame->lines_count - 1U] + frame->moved;
    BK_ASSERT(next >= 0);
    bool is_one_sum = true;
    bool goes_after = false;
    for (uint32_t index = 0; index < edits->count && is_one_sum; index += 1) {
        const blk_edit *edit = &edits->all[index];
        // Whole lines that go before the next one move them all, as with `:g/x/t.`.
        const bool is_lines = edits_is_above(edits, edit, (uint64_t)next);
        goes_after = goes_after || is_lines;
        is_one_sum = is_lines || edit->end < (uint64_t)next || edit->start > (uint64_t)last ||
                     (edit->end == (uint64_t)next && edit->start < edit->end);
    }
    if (is_one_sum) {
        frame->moved += (int64_t)bk_vim_edits_move(edits, (uint32_t)next, goes_after) - next;
        return;
    }
    // The lines go from the first to the last one, and so do the edits.
    bk_vim_edits rest = *edits;
    int64_t moved = 0; // By the ones that are before the rest.
    for (uint32_t index = frame->line_at; index < frame->lines_count; index += 1) {
        const int64_t line = (int64_t)frame->lines[index] + frame->moved;
        while (rest.count > 0 && rest.all[0].end < (uint64_t)line) {
            moved += (int64_t)rest.all[0].text_bytes -
                     (int64_t)(rest.all[0].end - rest.all[0].start);
            rest.all += 1;
            rest.count -= 1;
        }
        const uint32_t place = rest.count > 0 ? edits_move_line(&rest, (uint32_t)line)
                                              : (uint32_t)line;
        frame->lines[index] = (uint32_t)((int64_t)place + moved);
    }
    frame->moved = 0;
}

/// A line that `:s` breaks in some: the `:g` goes to the last one, which is the rest of it. The
/// text is the one after the edits, and so are the lines.
static void edits_break_lines(
    const bk_vim_window *window, bk_vim_frame *frame, const bk_vim_edits *edits) {
    int64_t moved = 0;
    BK_ASSERT(edits->are_replaced);
    BK_ASSERT(frame->line_at <= frame->lines_count);
    for (uint32_t index = 0; index < edits->count; index += 1) {
        const blk_edit *edit = &edits->all[index];
        const uint32_t start = (uint32_t)((int64_t)edit->start + moved);
        moved += (int64_t)edit->text_bytes - (int64_t)(edit->end - edit->start);
        uint32_t after = (uint32_t)edit->text_bytes; // The last line break.
        while (after > 0 && edit->text[after - 1U] != '\n') after -= 1;
        if (after == 0) continue;
        const uint32_t line = bk_vim_line_start(window, bk_vim_place_of(window, start).row);
        const uint32_t at = edits_line_from(frame, frame->line_at, line);
        if (at == frame->lines_count || edits_line_of(frame, at) != line) continue;
        frame->lines[at] = (uint32_t)((int64_t)start + after - frame->moved);
    }
}

/// Before some edits, while the text is as it was.
static void edits_drop_others(const bk_vim_window *window, const bk_vim_edits *edits) {
    struct blk_vim *vim = window->vim;
    BK_ASSERT(vim->frames_count <= BK_VIM_FRAMES_MAX);
    BK_ASSERT(edits->count > 0);
    for (uint32_t index = 0; index < vim->frames_count; index += 1) {
        bk_vim_frame *frame = &vim->frames[index];
        const bk_vim_window *other = &vim->windows[frame->window - 1U];
        if (frame->kind == BK_VIM_FRAME_GLOBAL && other->buffer == window->buffer) {
            edits_drop_lines(window, frame, edits);
        }
    }
}

/// What Replace mode of another window took away. The edits are of the text as it was, so the last
/// one goes first.
static void edits_move_replaced(bk_vim_insert *insert, const bk_vim_edits *edits) {
    BK_ASSERT(edits->count > 0);
    BK_ASSERT(insert->replaced_count <= insert->replaced_max);
    for (uint32_t index = edits->count; index > 0 && insert->replaced_count > 0; index -= 1) {
        const blk_edit *edit = &edits->all[index - 1U];
        bk_vim_replaced_move(insert, edit->start, edit->end, edit->text_bytes);
    }
}

/// Another window of the same document goes with its text.
static void edits_move_window(bk_vim_window *other, const bk_vim_edits *edits) {
    struct blk_vim *vim = other->vim;
    const bk_vim_scratch before = vim->scratch;
    uint32_t *places[BK_VIM_PLACES];
    const uint32_t anchor = other->selected_anchor;
    const uint32_t cursor = other->selected_cursor;
    const bk_vim_sides sides = {
        .anchor = {bk_vim_edits_move(edits, anchor, false), bk_vim_edits_move(edits, anchor, true)},
        .cursor = {bk_vim_edits_move(edits, cursor, false), bk_vim_edits_move(edits, cursor, true)},
        .is_cursor = other->cursor == cursor};
    BK_ASSERT(edits->count > 0);
    bk_vim_window_places(other, places);
    for (uint32_t index = 0; index < BK_VIM_PLACES; index += 1) {
        // What goes before the letters of the area is not in it.
        const bool goes_after = index < BK_VIM_PLACES_AREA && bk_vim_is_visual(other->mode);
        *places[index] = bk_vim_edits_move(edits, *places[index], goes_after);
    }
    other->surround.start = bk_vim_edits_move(edits, other->surround.start, true);
    other->surround.end = bk_vim_edits_move(edits, other->surround.end, false);
    const uint32_t line = other->insert.one_command_start;
    if (line != BK_VIM_NOWHERE) {
        bk_vim_insert_command_goes(other, bk_vim_edits_move(edits, line, true));
    }
    bk_vim_follow_editor(other, &sides);
    edits_move_replaced(&other->insert, edits);
    bk_vim_insert_indent_goes(other);
    if (vim->block_window == other->id) { // It goes on only where its cursor is.
        other->insert.block_count = 0;
        other->insert.rows_waiting = 0;
        vim->block_window = 0;
    }
    // What was read may have had no room, which is not of the window that edits.
    bk_vim_scratch_return(&vim->scratch, before.used);
    vim->scratch = before;
    BK_ASSERT(!vim->scratch.is_full);
}

/// The other windows of the same document, and the commands that go line by line. A window that did
/// not see the text of `before` stays: its next key sees that the text is another one.
static void edits_move_others(bk_vim_window *window, const bk_vim_edits *edits, uint64_t before) {
    struct blk_vim *vim = window->vim;
    BK_ASSERT(vim->frames_count <= BK_VIM_FRAMES_MAX);
    for (uint32_t index = 0; index < vim->frames_count; index += 1) {
        bk_vim_frame *frame = &vim->frames[index];
        const bk_vim_window *other = &vim->windows[frame->window - 1U];
        if (frame->lines == NULL || other->buffer != window->buffer) continue;
        edits_move_frame(frame, edits);
        if (edits->are_replaced) edits_break_lines(window, frame, edits);
    }
    for (uint32_t index = 0; index < vim->windows_max; index += 1) {
        bk_vim_window *other = &vim->windows[index];
        if (other == window || other->buffer != window->buffer) continue;
        BK_ASSERT(other->vim == vim);
        if (other->version != before) continue;
        edits_move_window(other, edits);
        other->version = window->version;
        other->change_has_others = true;
    }
}

/// The first edit that ends at a place or after it, or that starts there or after with `by_start`.
static uint32_t edits_first(const bk_vim_edits *edits, uint32_t place, bool by_start) {
    uint32_t low = 0;
    uint32_t high = edits->count;
    while (low < high) {
        const uint32_t middle = low + ((high - low) / 2U);
        const blk_edit *edit = &edits->all[middle];
        if ((by_start ? edit->start : edit->end) < place) {
            low = middle + 1U;
        } else {
            high = middle;
        }
    }
    BK_ASSERT(low <= edits->count);
    return low;
}

/// A mark where whole lines go in. It takes note of the place where it goes.
static void edits_mark_lines(
    const bk_vim_window *window, const bk_vim_edits *edits, bk_vim_mark *mark) {
    const uint32_t place = bk_vim_mark_place(window, mark);
    const uint32_t first = edits_first(edits, place, true);
    BK_ASSERT(mark->is_set);
    if (first == edits->count) return;
    if (!edits_is_above(edits, &edits->all[first], place)) return;
    mark->next = bk_vim_edits_move(edits, place, true);
    BK_ASSERT(mark->next > 0);
}

/// A mark in the blanks that a line break takes the place of stays in its line, at the end.
static void edits_mark_blanks(
    const bk_vim_window *window, const bk_vim_edits *edits, bk_vim_mark *mark) {
    const uint32_t place = bk_vim_mark_place(window, mark);
    const uint32_t first = edits_first(edits, place, false);
    BK_ASSERT(edits->are_breaks);
    if (first == edits->count) return;
    const blk_edit *edit = &edits->all[first];
    if (edit->start >= place || edit->end == place) return;
    // Zero is nothing to do: its anchor goes to the start of the text by itself.
    mark->next = bk_vim_edits_move(edits, place, false);
    BK_ASSERT(edit->start < edit->end);
}

typedef enum edits_reach {
    EDITS_OUT,     // The lines around change, and this one is the same.
    EDITS_IN_LINE, // The line is still there, and other letters are in it.
    EDITS_SPLIT,   // The same, but its last letters are in another line.
    EDITS_BREAK,   // It is taken out, or joined with the one before.
} edits_reach;

/// What an edit does to a line. The text is as it was.
static edits_reach edits_reach_of(const bk_vim_window *window, const bk_vim_edits *edits,
    const blk_edit *edit, uint32_t start, uint32_t end) {
    const bk_vim_text text = {.bytes = edit->text, .size = (uint32_t)edit->text_bytes};
    const bool ends_line = text.size > 0 && text.bytes[text.size - 1U] == '\n';
    BK_ASSERT(start <= end);
    BK_ASSERT(edit->end >= start);
    if (edit->start < start) {
        const bool is_before = edit->end == start && (ends_line || text.size == 0) &&
                               bk_vim_place_of(window, (uint32_t)edit->start).column == 0;
        return is_before ? EDITS_OUT : EDITS_BREAK;
    }
    if (edit->end > end && edit->start == start) return EDITS_BREAK;
    if (edits_is_above(edits, edit, start)) return EDITS_OUT;
    if (edit->start == end && text.size > 0 && text.bytes[0] == '\n') return EDITS_OUT;
    return bk_vim_text_count(text, '\n') == 0 ? EDITS_IN_LINE : EDITS_SPLIT;
}

/// A mark is a line and a column, as in Vim: what comes or goes in its line does not move it, also
/// if the line is cut before it. If its line is joined it goes with its letter, as its anchor does.
/// `last` is where the last line with an edit ends.
static void edits_mark_column(
    const bk_vim_window *window, const bk_vim_edits *edits, bk_vim_mark *mark, uint32_t last) {
    const uint32_t place = bk_vim_mark_place(window, mark);
    BK_ASSERT(edits->count > 0);
    // The usual ones, without looking for their line: nothing before it changes, or not in it.
    if (edits->all[0].start > place || place > last) return;
    const bk_vim_place at = bk_vim_place_of(window, place);
    const uint32_t start = place - at.column;
    const uint32_t column = at.column + mark->over;
    if (column == 0 || edits->all[edits->count - 1U].end < start) return;
    const uint32_t end = bk_vim_line_end(window, at.row);
    bool has_lines = false;
    bool is_in_line = false;
    bool is_split = false;
    for (uint32_t index = edits_first(edits, start, false); index < edits->count; index += 1) {
        const blk_edit *edit = &edits->all[index];
        if (edit->start > end) break;
        const edits_reach reach = edits_reach_of(window, edits, edit, start, end);
        if (reach == EDITS_BREAK) return;
        has_lines = has_lines || (reach == EDITS_OUT && edit->start == start);
        is_in_line = is_in_line || reach != EDITS_OUT;
        is_split = is_split || reach == EDITS_SPLIT;
    }
    if (!is_in_line || (is_split && has_lines)) return;
    if (is_split) bk_vim_mark_set(window, mark, start); // So its anchor stays in the line.
    mark->is_in_line = mark->is_set;
    mark->next = mark->is_set ? column + 1U : 0U;
    BK_ASSERT(mark->next != 1U);
}

/// Before the edits it takes note of where the mark goes. Some only go with the text, and for them
/// `last` is BK_VIM_NOWHERE.
static void edits_mark_next(
    const bk_vim_window *window, const bk_vim_edits *edits, bk_vim_mark *mark, uint32_t last) {
    BK_ASSERT(mark->next == 0);
    BK_ASSERT(!mark->is_in_line);
    if (!mark->is_set) return;
    if (mark->is_leaving) return; // `bk_vim_marks_left` says where it goes, or that it stays.
    if (edits->are_lines) edits_mark_lines(window, edits, mark);
    if (edits->are_breaks) edits_mark_blanks(window, edits, mark);
    if (mark->next == 0 && last != BK_VIM_NOWHERE) edits_mark_column(window, edits, mark, last);
}

void bk_vim_mark_to_column(
    const bk_vim_window *window, bk_vim_mark *mark, uint32_t row, uint32_t column) {
    const bk_vim_place at = bk_vim_in_line(window, (bk_vim_place){.row = row, .column = column});
    const uint32_t place = bk_vim_byte_of(window, at);
    BK_ASSERT(mark->is_set);
    BK_ASSERT(at.row == row);
    if (bk_vim_mark_place(window, mark) != place) bk_vim_mark_set(window, mark, place);
    const uint32_t size = bk_vim_line_size(window, row);
    mark->over = column > size ? column - size : 0U;
}

/// After the edits, or without them, it goes there.
static void edits_mark_done(const bk_vim_window *window, bk_vim_mark *mark, bool is_done) {
    const uint32_t next = mark->next;
    const bool is_in_line = mark->is_in_line;
    mark->next = 0;
    mark->is_in_line = false;
    BK_ASSERT(next == 0 || mark->is_set);
    if (next == 0 || (!is_done && !is_in_line)) return;
    if (is_in_line) { // Its anchor is still in the line, also if nothing was done.
        const uint32_t row = bk_vim_place_of(window, bk_vim_mark_place(window, mark)).row;
        bk_vim_mark_to_column(window, mark, row, next - 1U);
    } else {
        bk_vim_mark_set(window, mark, next);
    }
    BK_ASSERT(mark->next == 0);
}

/// `edits` is NULL after them.
static void edits_marks(bk_vim_window *window, const bk_vim_edits *edits, bool is_done) {
    struct blk_vim *vim = window->vim;
    bk_vim_buffer *buffer = window->buffer;
    BK_ASSERT(buffer != NULL);
    BK_ASSERT(edits == NULL || edits->count > 0);
    uint32_t last = 0;
    if (edits != NULL) {
        const uint32_t end = (uint32_t)edits->all[edits->count - 1U].end;
        last = edits->are_breaks ? BK_VIM_NOWHERE
                                 : bk_vim_line_end(window, bk_vim_place_of(window, end).row);
    }
    for (uint32_t index = 0; index < BK_VIM_MARKS + BK_VIM_MARK_SPECIALS; index += 1) {
        const bool is_letter = index < BK_VIM_MARKS;
        bk_vim_mark *mark = is_letter ? &buffer->marks[index]
                                      : &buffer->specials[index - BK_VIM_MARKS];
        const bool keeps_column = is_letter || bk_vim_special_keeps_column(index - BK_VIM_MARKS);
        edits == NULL ? edits_mark_done(window, mark, is_done)
                      : edits_mark_next(window, edits, mark, keeps_column ? last : BK_VIM_NOWHERE);
    }
    for (uint32_t index = 0; index < buffer->changes_count; index += 1) {
        bk_vim_mark *mark = &buffer->changes[index];
        edits == NULL ? edits_mark_done(window, mark, is_done)
                      : edits_mark_next(window, edits, mark, last);
    }
    for (uint32_t index = 0; index < vim->windows_max; index += 1) {
        bk_vim_window *other = &vim->windows[index];
        if (other->buffer != buffer) continue;
        BK_ASSERT(other->jumps_count <= BK_VIM_JUMPS_MAX);
        for (uint32_t jump = 0; jump < other->jumps_count + 2U; jump += 1) {
            bk_vim_mark *mark = jump < other->jumps_count    ? &other->jumps[jump]
                                : jump == other->jumps_count ? &other->jump_mark
                                                             : &other->jump_mark_before;
            edits == NULL ? edits_mark_done(window, mark, is_done)
                          : edits_mark_next(window, edits, mark, last);
        }
    }
}

static blk_command edits_command(const bk_vim_window *window, const bk_vim_edits *edits) {
    BK_ASSERT(edits->count > 0);
    BK_ASSERT(edits->all != NULL);
    return (blk_command){.size = sizeof(blk_command),
        .flags = window->change_has_edits ? BLK_COMMAND_CONTINUES : 0U,
        .edits = edits->all,
        .count = edits->count,
        .tag = window->change_tag};
}

bool bk_vim_edits_fit(bk_vim_window *window, const bk_vim_edits *edits) {
    BK_ASSERT(window->change_depth > 0);
    BK_ASSERT(window->buffer != NULL);
    if (window->vim->scratch.is_full) return false;
    if (edits->count == 0) return true;
    bk_vim_room_step(window, edits->count);
    const blk_command command = edits_command(window, edits);
    return bk_vim_room_fits(window, &command);
}

/// The clock of the app, in seconds.
static uint32_t edits_second(const struct blk_vim *vim) {
    const uint64_t second = vim->time_ms / 1000U;
    const uint32_t kept = second < UINT32_MAX ? (uint32_t)second : UINT32_MAX - 1U;
    BK_ASSERT(kept < UINT32_MAX);
    BK_ASSERT(kept <= second);
    return kept;
}

void bk_vim_undo_second_after(bk_vim_window *window) {
    BK_ASSERT(window->buffer != NULL);
    window->buffer->undo_second = edits_second(window->vim) + 1U;
    BK_ASSERT(window->buffer->undo_second > 0);
}

void bk_vim_undo_second_now(bk_vim_window *window, uint32_t tag) {
    const bk_vim_undo_cursor *known = &window->buffer->undo_cursors[tag % BK_VIM_UNDO_CURSORS];
    BK_ASSERT(window->buffer->document != NULL);
    BK_ASSERT(known->tag == 0 || known->tag >= BLK_VIM_TAG_FIRST);
    if (tag != 0 && known->tag == tag) window->buffer->undo_second = known->second;
}

static bool edits_do(bk_vim_window *window, const bk_vim_edits *edits) {
    const struct blk_vim *vim = window->vim;
    if (vim->scratch.is_full) return false;
    if (edits->count == 0) return true;
    bk_vim_change_begin(window);
    BK_ASSERT(window->change_depth > 0);
    // Between two keys of an insert somebody else may have changed the text: that is another step.
    const uint64_t before = bk_vim_version(window);
    if (window->version != before) bk_vim_change_again(window);
    if (!bk_vim_edits_fit(window, edits)) {
        bk_vim_change_end(window);
        return false;
    }
    blk_command command = edits_command(window, edits);
    command.flags |= bk_vim_room_flags(window);
    const bool is_first = !window->change_has_edits;
    const bk_vim_undo_marks marks = is_first ? bk_vim_marks_now(window) : (bk_vim_undo_marks){0};
    bk_vim_last_line_keep(window, edits);
    edits_drop_others(window, edits);
    edits_marks(window, edits, false);
    blk_answer answer = {.size = sizeof(answer)};
    const blk_result done = blk_document_edit(window->buffer->document, &command, &answer);
    bk_vim_letters_moved(window->vim); // Also if it is refused.
    bk_vim_room_said(window, done, &answer);
    if (done == BLK_OK) {
        window->version = bk_vim_version(window);
        bk_vim_last_line_wrote(window, before);
        // One that changes nothing, as `gUU` in an empty line, opens no step in the document: with
        // one that went on after it, the step of before would be taken back too.
        const bool is_edit = window->version != before;
        if (is_edit && is_first) {
            bk_vim_marks_keep(window, &marks);
            window->buffer->undo_cursors[window->change_tag % BK_VIM_UNDO_CURSORS] =
                (bk_vim_undo_cursor){.tag = window->change_tag,
                    .cursor = window->change_cursor,
                    .second = edits_second(window->vim),
                    .is_around = window->change_is_around};
            bk_vim_undo_second_after(window);
        }
        // A step that does more than to move some lines is not known.
        window->buffer->undo_moved[window->change_tag % BK_VIM_UNDO_MOVED].tag = 0;
        window->change_has_edits = window->change_has_edits || is_edit;
        window->change_is_undone = window->change_is_undone && !is_edit;
        if (is_edit) window->has_typed_cursor = false; // It is of the step that has it now.
        window->change_has_own = window->change_has_own || !edits->are_same;
        window->change_mark = window->change_next_mark; // The one of an edit before is old.
        edits_move_others(window, edits, before);
    }
    edits_marks(window, NULL, done == BLK_OK);
    BK_ASSERT(done == BLK_OK || vim->scratch.is_full);
    bk_vim_change_end(window);
    return done == BLK_OK;
}

/// The questions of the other windows that went with the text: the match that they ask about may
/// not be there. They give back the mark of `''` and put the ones of what they changed, so before
/// it every mark is in its new place.
static void edits_end_questions(const bk_vim_window *window) {
    struct blk_vim *vim = window->vim;
    BK_ASSERT(window->buffer != NULL);
    BK_ASSERT(!window->buffer->has_leaving);
    for (uint32_t index = 0; index < vim->windows_max; index += 1) {
        bk_vim_window *other = &vim->windows[index];
        if (other == window || other->buffer != window->buffer) continue;
        if (other->version != window->version) continue; // Its next key sees the text, and ends it.
        const bk_vim_scratch before = vim->scratch;
        if (other->line.is_confirm && other->jump_mark_before.is_set) BK_SEEN(VIM_QUESTION_MARK);
        bk_vim_run_forget_question(other);
        // What it says may have no room, which is not of the window that edits.
        bk_vim_scratch_return(&vim->scratch, before.used);
        vim->scratch = before;
        BK_ASSERT(!vim->scratch.is_full);
    }
}

bool bk_vim_edits_apply(bk_vim_window *window, const bk_vim_edits *edits) {
    BK_ASSERT(window->buffer != NULL);
    BK_ASSERT(window->vim != NULL);
    const bool is_done = edits_do(window, edits);
    window->change_next_mark = BK_VIM_NOWHERE;
    bk_vim_marks_left(window, is_done);
    if (is_done && edits->count > 0) edits_end_questions(window);
    return is_done;
}

void bk_vim_change_at(bk_vim_window *window, uint32_t place) {
    BK_ASSERT(window->buffer != NULL);
    BK_ASSERT(place != BK_VIM_NOWHERE);
    window->change_next_mark = place;
}

bool bk_vim_change(bk_vim_window *window, uint32_t start, uint32_t end, bk_vim_text text) {
    BK_ASSERT(start <= end);
    blk_edit edit = {.start = start, .end = end, .text = text.bytes, .text_bytes = text.size};
    const bk_vim_edits edits = {
        .scratch = &window->vim->scratch, .all = &edit, .count = 1, .room = 1};
    BK_ASSERT(end <= bk_vim_size(window));
    return bk_vim_edits_apply(window, &edits);
}

bool bk_vim_change_gone(bk_vim_window *window, uint32_t start, uint32_t end) {
    BK_ASSERT(start < end);
    blk_edit edit = {.start = start, .end = end};
    const bk_vim_edits edits = {.scratch = &window->vim->scratch,
        .all = &edit,
        .count = 1,
        .room = 1,
        .are_joins = true,
        .is_region = true};
    BK_ASSERT(end <= bk_vim_size(window));
    return bk_vim_edits_apply(window, &edits);
}

bool bk_vim_change_lines(bk_vim_window *window, uint32_t place, bk_vim_text text, bool is_below) {
    BK_ASSERT(place <= bk_vim_size(window));
    BK_ASSERT(is_below || bk_vim_place_of(window, place).column == 0);
    bk_vim_edits edits = bk_vim_edits_open(window);
    bk_vim_edits_add(&edits, place, place, text);
    edits.are_lines = true;
    edits.is_last_below = is_below;
    return bk_vim_edits_apply(window, &edits);
}

bool bk_vim_change_fits(bk_vim_window *window, uint32_t start, uint32_t end, bk_vim_text text) {
    BK_ASSERT(start <= end);
    blk_edit edit = {.start = start, .end = end, .text = text.bytes, .text_bytes = text.size};
    const bk_vim_edits edits = {
        .scratch = &window->vim->scratch, .all = &edit, .count = 1, .room = 1};
    BK_ASSERT(end <= bk_vim_size(window));
    return bk_vim_edits_fit(window, &edits);
}

/// Zero is no tag, and an app that uses small ones does not find its own here.
static uint32_t edits_tag_next(struct blk_vim *vim) {
    BK_ASSERT(vim != NULL);
    vim->tag_next += 1;
    if (vim->tag_next < BLK_VIM_TAG_FIRST) vim->tag_next = BLK_VIM_TAG_FIRST;
    BK_ASSERT(vim->tag_next != 0);
    return vim->tag_next;
}

void bk_vim_change_again(bk_vim_window *window) {
    BK_ASSERT(window->buffer != NULL);
    window->change_version = 0;
    window->insert.has_kept_line = false;
    window->ends_places_step = window->has_places_step;
    if (window->change_depth == 0 || !window->change_has_edits) return;
    // What was done until now is a place of its own.
    if (window->change_has_own) bk_vim_changes_add(window, window->cursor, window->change_tag);
    window->change_has_edits = false;
    window->change_has_own = false;
    window->change_is_joined = false;
    window->change_cursor = window->cursor;
    window->change_is_around = false;
    window->change_tag = edits_tag_next(window->vim);
    BK_ASSERT(window->change_tag >= BLK_VIM_TAG_FIRST);
}

void bk_vim_change_around(bk_vim_window *window, uint32_t first, uint32_t last) {
    BK_ASSERT(first <= last);
    BK_ASSERT(last <= bk_vim_row_last(window));
    BK_ASSERT(window->change_depth > 0);  // Who opens it later forgets this.
    if (window->change_has_edits) return; // The step has its first lines already.
    const uint32_t row = bk_vim_place_of(window, window->change_cursor).row;
    window->change_is_around = row + 1U >= first && row <= last + 1U;
}

void bk_vim_change_typed(bk_vim_window *window) {
    BK_ASSERT(window->mode <= BK_VIM_COMMAND_LINE);
    BK_ASSERT(window->buffer != NULL);
    if (window->mode == BK_VIM_COMMAND_LINE) return;
    const bool inserts = window->mode == BK_VIM_INSERT || window->mode == BK_VIM_REPLACE;
    if (!inserts) window->change_version = 0;
    const bool ends_places = window->ends_places_step;
    if (inserts && window->insert.has_moved) bk_vim_change_again(window);
    if (inserts && window->insert.has_jumped) window->ends_places_step = ends_places;
    const bk_vim_pending *pending = &window->pending;
    const bool is_first = pending->keys_count == 0 && pending->op == BK_VIM_OP_NONE &&
                          pending->await == BK_VIM_AWAIT_NONE;
    // The one of CTRL-O is a part of its insert.
    const bool is_inside = window->held.is_held || window->insert.one_command != 0;
    if (window->mode != BK_VIM_NORMAL || !is_first || is_inside) return;
    window->typed_cursor = window->cursor;
    window->has_typed_cursor = true;
}

void bk_vim_change_begin(bk_vim_window *window) {
    BK_ASSERT(window->change_depth < UINT32_MAX);
    if (window->change_depth == 0) {
        const uint32_t next = window->change_next_cursor;
        const bool is_joined = window->change_version != 0 &&
                               window->change_version == bk_vim_version(window);
        window->change_next_cursor = BK_VIM_NOWHERE;
        window->change_is_joined = is_joined;
        window->change_has_edits = is_joined;
        window->change_has_own = false;
        if (!is_joined) {
            window->change_cursor = next != BK_VIM_NOWHERE ? next : window->cursor;
            if (window->has_typed_cursor) window->change_cursor = window->typed_cursor;
            window->change_is_around = false;
            window->change_tag = edits_tag_next(window->vim);
            window->ends_places_step = window->has_places_step;
        }
        window->change_is_undone = false;
    } else if (window->change_is_undone && !window->change_has_edits) {
        window->change_cursor = window->cursor;
        window->change_is_around = false;
    }
    window->change_depth += 1;
    BK_ASSERT(window->change_tag >= BLK_VIM_TAG_FIRST);
}

void bk_vim_change_end(bk_vim_window *window) {
    BK_ASSERT(window->change_depth > 0);
    window->change_depth -= 1;
    if (window->change_depth > 0) { // One of `:normal` in a line, and another one comes.
        if (window->change_has_own && window->change_mark != BK_VIM_NOWHERE) {
            bk_vim_changes_add(window, window->change_mark, window->change_tag);
        }
        return;
    }
    const uint32_t mark = window->change_mark != BK_VIM_NOWHERE ? window->change_mark
                                                                : window->cursor;
    window->change_mark = BK_VIM_NOWHERE;
    window->change_version = window->change_has_edits ? bk_vim_version(window) : 0U;
    window->change_has_edits = false;
    if (!window->change_has_own) return;
    window->change_has_own = false;
    bk_vim_mark_set(window, &window->buffer->specials[BK_VIM_MARK_CHANGE], mark);
    bk_vim_changes_add(window, mark, window->change_tag);
    BK_ASSERT(window->change_mark == BK_VIM_NOWHERE);
}

uint32_t bk_vim_undo_cursor_of(const bk_vim_window *window, uint32_t tag) {
    const bk_vim_undo_cursor *found = &window->buffer->undo_cursors[tag % BK_VIM_UNDO_CURSORS];
    BK_ASSERT(found->tag == 0 || found->tag >= BLK_VIM_TAG_FIRST);
    BK_ASSERT(found->tag % BK_VIM_UNDO_CURSORS == tag % BK_VIM_UNDO_CURSORS || found->tag == 0);
    return found->tag == tag && tag != 0 ? found->cursor : BK_VIM_NOWHERE;
}

bool bk_vim_undo_is_around(const bk_vim_window *window, uint32_t tag) {
    const bk_vim_undo_cursor *found = &window->buffer->undo_cursors[tag % BK_VIM_UNDO_CURSORS];
    BK_ASSERT(found->tag == 0 || found->tag >= BLK_VIM_TAG_FIRST);
    BK_ASSERT(!found->is_around || found->tag != 0);
    return found->tag == tag && found->is_around;
}

void bk_vim_mark_set(const bk_vim_window *window, bk_vim_mark *mark, uint32_t place) {
    // The unit has no room and starts again, and nothing takes back the marks of its end (#806).
    const bk_vim_room *room = &window->vim->room;
    if (room->is_open && room->is_lacking) return;
    bk_vim_mark_clear(window, mark);
    BK_ASSERT(!mark->is_set);
    const uint32_t size = bk_vim_size(window);
    const bk_vim_place inside = bk_vim_place_of(window, place < size ? place : size);
    // A document without room for one more anchor has one mark less, and nothing else.
    mark->is_set = blk_anchor_add(window->buffer->document, bk_vim_byte_of(window, inside),
                       BLK_SIDE_BEFORE, &mark->anchor) == BLK_OK;
    mark->over = 0;
}

void bk_vim_mark_clear(const bk_vim_window *window, bk_vim_mark *mark) {
    BK_ASSERT(window->buffer->document != NULL);
    if (!mark->is_set) return;
    const blk_result removed = blk_anchor_remove(window->buffer->document, mark->anchor);
    BK_ASSERT(removed == BLK_OK);
    mark->is_set = false;
}

uint32_t bk_vim_mark_place(const bk_vim_window *window, const bk_vim_mark *mark) {
    if (!mark->is_set) return BK_VIM_NOWHERE;
    uint64_t place = 0;
    const blk_result found = blk_anchor_place(window->buffer->document, mark->anchor, &place);
    BK_ASSERT(found == BLK_OK);
    BK_ASSERT(place < BK_VIM_NOWHERE);
    return (uint32_t)place;
}

void bk_vim_change_marks(const bk_vim_window *window, uint32_t start, uint32_t end) {
    BK_ASSERT(window->buffer != NULL);
    BK_ASSERT(start <= end);
    bk_vim_mark_set(window, &window->buffer->specials[BK_VIM_MARK_START], start);
    bk_vim_mark_set(window, &window->buffer->specials[BK_VIM_MARK_END], end);
}

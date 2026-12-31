// Undo and redo, and where they leave the cursor: `u_undoredo` of Vim.
#define BLK_UNSTABLE
#include "vim/operators.h"

#include "base/assert.h"

#include "blinky.h"
#include "vim/changes.h"
#include "vim/edits.h"
#include "vim/events.h"
#include "vim/ex.h"
#include "vim/follow.h"
#include "vim/jumps.h"
#include "vim/key.h"
#include "vim/last_line.h"
#include "vim/line_marks.h"
#include "vim/lines.h"
#include "vim/room.h"
#include "vim/scratch.h"
#include "vim/structs.h"
#include "vim/typeahead.h"

#include <stdbool.h>
#include <stddef.h>
#include <stdint.h>

#define CHANGES_AT_ONCE 64U

/// What the last undo or redo did to the text. It is read from the last change to the first one.
typedef struct undo_changes {
    const bk_vim_place *old; // Where the cursor was before the step, or NULL if nobody knows.
    uint32_t row_first;      // Of all the places that changed.
    uint32_t row;            // Where a redo goes if nothing changed near `old`.
    uint32_t row_gone;       // The same, if the step only took lines out.
    uint32_t mark_first;     // The lines of `[ and `], which count the ones that went away too.
    uint32_t mark_last;
    int64_t bytes_after; // What the changes that were read move the ones before them.
    int64_t rows_after;
    uint64_t start; // Of the last one that was read.
    bool is_down;   // Lines that go down: Vim writes them there first.
    bool is_near;   // Something changed in the line of `old`, or in the one before or after it.
} undo_changes;

/// The lines that a change left, as `u_undoredo` of Vim counts them.
typedef struct undo_lines {
    uint32_t first;
    uint32_t count; // Zero if it only took whole lines out.
} undo_lines;

/// A change that starts at the end of a line with a line break is of the lines after it. `moved` is
/// what the changes after this one moved it.
static undo_lines undo_lines_of(
    const bk_vim_window *window, const blk_change *change, int64_t moved) {
    const uint32_t first = (uint32_t)change->start.line;
    const uint32_t gone = (uint32_t)(change->end_old.line - change->start.line);
    const uint32_t come = (uint32_t)(change->end_new.line - change->start.line);
    const int64_t size = bk_vim_size(window);
    const int64_t start = (int64_t)change->start.byte + moved;
    const int64_t end = (int64_t)change->end_new.byte + moved;
    BK_ASSERT(change->start.line <= change->end_old.line);
    BK_ASSERT(change->start.line <= change->end_new.line);
    // A change after it may have written over its place.
    bool is_whole = false;
    if (gone != come && start >= 0 && end <= size) {
        const bk_vim_place at = bk_vim_place_of(window, (uint32_t)start);
        const bk_vim_place after = bk_vim_place_of(window, (uint32_t)end);
        // One that cuts a line, or takes the place of its letters, is of that line too.
        const bool is_between = gone > 0 || change->end_old.byte == change->start.byte;
        const bool is_after = is_between && after.column == bk_vim_line_size(window, after.row);
        if (is_after && at.column > 0 && at.column == bk_vim_line_size(window, at.row)) {
            return (undo_lines){.first = first + 1U, .count = come};
        }
        is_whole = is_between && at.column == 0 && after.column == 0;
    }
    return (undo_lines){.first = first, .count = is_whole ? come : come + 1U};
}

/// One change more. The ones of one command go from the end of the text to its start, and Vim does
/// them from the start.
static void undo_add(const bk_vim_window *window, undo_changes *all, const blk_change *change) {
    if (change->start.byte < all->start) {
        all->bytes_after = 0;
        all->rows_after = 0;
    }
    const undo_lines lines = undo_lines_of(window, change, all->bytes_after);
    const int64_t moved = all->is_down ? 0 : all->rows_after;
    const uint32_t first = moved < -(int64_t)lines.first ? 0U
                                                         : (uint32_t)((int64_t)lines.first + moved);
    BK_ASSERT(change->start.line < BK_VIM_NOWHERE);
    if (change->start.line < all->row_first) all->row_first = (uint32_t)change->start.line;
    if (lines.count > 0 && first < all->row) all->row = first;
    if (first > all->row_gone) all->row_gone = first;
    const uint32_t end = lines.count == 0 ? first : first + lines.count - 1U;
    if (first < all->mark_first) all->mark_first = first;
    if (end > all->mark_last) all->mark_last = end;
    if (all->old != NULL) {
        const uint64_t row = all->old->row;
        all->is_near = all->is_near || (row + 1U >= first && row <= (uint64_t)first + lines.count);
    }
    all->start = change->start.byte;
    all->bytes_after += (int64_t)change->end_new.byte - (int64_t)change->end_old.byte;
    all->rows_after += (int64_t)change->end_new.line - (int64_t)change->end_old.line;
    BK_ASSERT(all->row_first <= change->start.line);
}

/// Goes through what the last undo or redo changed.
static undo_changes undo_follow(
    const bk_vim_window *window, const bk_vim_place *old, bool is_down) {
    const blk_document *document = window->buffer->document;
    BK_ASSERT(document != NULL);
    undo_changes all = {.old = old,
        .row_first = BK_VIM_NOWHERE,
        .row = BK_VIM_NOWHERE,
        .mark_first = BK_VIM_NOWHERE,
        .is_down = is_down};
    blk_change changes[CHANGES_AT_ONCE];
    uint32_t left = blk_document_changes(document, NULL, 0);
    while (left > 0) {
        const uint32_t here = left < CHANGES_AT_ONCE ? left : CHANGES_AT_ONCE;
        (void)blk_document_changes_from(document, left - here, changes, here);
        for (uint32_t index = here; index > 0; index -= 1) {
            undo_add(window, &all, &changes[index - 1U]);
        }
        left -= here;
    }
    if (all.row == BK_VIM_NOWHERE) all.row = all.row_gone;
    BK_ASSERT(left == 0);
    return all;
}

/// `old` is where the command was typed, in the text without the step. An undo goes back there, and
/// so does a redo if something changed near it. If not, or if nobody knows the place, the cursor
/// goes to the first line that changed, in the column that it wants.
static void undo_cursor(bk_vim_window *window, const undo_changes *changes, bool is_redo) {
    const bk_vim_place *old = changes->old;
    const uint32_t last = bk_vim_row_last(window);
    const uint32_t first = old != NULL ? changes->row : changes->row_first;
    // Near it, but the text ends before its line: the cursor goes to the last one.
    const bool is_short = is_redo && changes->is_near && old->row > last;
    const uint32_t row = first < last && !is_short ? first : last;
    // The line after it is near too, as what `o` opens.
    const bool is_there = old != NULL && old->row <= last;
    if (is_there && (!is_redo || changes->is_near || row == old->row + 1U)) {
        window->cursor = bk_vim_byte_on_letter(window, *old);
    } else {
        const uint32_t want = bk_vim_want(window);
        window->cursor = bk_vim_line_start(window, row) + bk_vim_line_column(window, row, want);
        BK_ASSERT(row <= last);
    }
    window->wants_again = true;
    BK_ASSERT(window->cursor <= bk_vim_size(window));
    // `. is the start of the first line, whatever the letter that changed.
    const uint32_t mark = changes->row_first < last ? changes->row_first : last;
    bk_vim_mark_set(
        window, &window->buffer->specials[BK_VIM_MARK_CHANGE], bk_vim_line_start(window, mark));
}

/// `[ and `] are the starts of the first line and of the last one, as `u_undoredo` leaves them.
static void undo_marks(bk_vim_window *window, const undo_changes *changes) {
    if (changes->mark_first == BK_VIM_NOWHERE) return; // Others took out all that it had.
    const uint32_t last = bk_vim_row_last(window);
    const uint32_t first = changes->mark_first < last ? changes->mark_first : last;
    const uint32_t end = changes->mark_last < last ? changes->mark_last : last;
    bk_vim_mark *marks = window->buffer->specials;
    BK_ASSERT(first <= end);
    BK_ASSERT(end <= last);
    bk_vim_mark_set(window, &marks[BK_VIM_MARK_START], bk_vim_line_start(window, first));
    bk_vim_mark_set(window, &marks[BK_VIM_MARK_END], bk_vim_line_start(window, end));
}

/// What is known of the next step, before it is done.
typedef struct undo_step {
    uint32_t saved; // Where its command was typed, or BK_VIM_NOWHERE.
    bk_vim_place old;
    bk_vim_followers followers;
    bool has_followers;
    bool is_around; // `old` was in the lines of its operator, or beside them.
    bool is_down;   // It only moves lines, and down.
} undo_step;

/// The place is of the text without the step: the one before a redo, or the one after an undo.
static void undo_place(const bk_vim_window *window, undo_step *step) {
    const uint32_t size = bk_vim_size(window);
    BK_ASSERT(window->buffer != NULL);
    if (step->saved == BK_VIM_NOWHERE) return;
    step->old = bk_vim_place_of(window, step->saved < size ? step->saved : size);
    BK_ASSERT(step->old.column <= size);
}

/// Also the marks that go with the lines that the step moves.
static undo_step undo_look(bk_vim_window *window, bool is_redo) {
    const blk_document *document = window->buffer->document;
    undo_step step = {.saved = BK_VIM_NOWHERE};
    uint32_t tag = 0;
    bk_vim_lines_moved moved = {0};
    BK_ASSERT(document != NULL);
    if (blk_document_undo_tag(document, is_redo ? 1U : 0U, &tag) != BLK_OK) return step;
    step.saved = bk_vim_undo_cursor_of(window, tag);
    step.is_around = bk_vim_undo_is_around(window, tag);
    if (is_redo) undo_place(window, &step);
    if (!bk_vim_moved_of(window, tag, is_redo, &moved)) return step;
    BK_ASSERT(moved.bytes > 0);
    step.is_down = moved.to > moved.start;
    step.has_followers = bk_vim_followers_find(window, &moved, &step.followers);
    if (!step.has_followers) window->vim->scratch.is_full = false; // The step goes without them.
    return step;
}

/// The steps that are left are keys, as if somebody typed them. The line of nothing under them ends
/// after the last one, and until then the command is not at its end, for a CTRL-O or for a jump.
static bool undo_later(bk_vim_window *window, uint32_t left, bool is_redo, bool rings) {
    uint32_t keys[12] = {0};
    uint32_t first = sizeof(keys) / sizeof(keys[0]);
    uint32_t number = left;
    BK_ASSERT(left > 0);
    first -= 1;
    keys[first] = rings ? (is_redo ? BK_VIM_CTRL('r') : (uint32_t)'u')
                        : (uint32_t)(is_redo ? '+' : '-');
    if (!rings) {
        first -= 1;
        keys[first] = 'g';
    }
    while (number > 0) {
        first -= 1;
        keys[first] = (uint32_t)'0' + (number % 10U);
        number /= 10U;
    }
    BK_ASSERT(keys[first] != '0');
    if (!bk_vim_ex_open(window, (bk_vim_text){0})) return false;
    window->vim->frames[window->vim->frames_count - 1U].is_rest = true;
    window->message_stays = window->message.size > 0; // They are no keys of a person.
    return bk_vim_stuff(window->vim, keys + first, (sizeof(keys) / sizeof(keys[0])) - first, false);
}

/// One step. BLK_NOTHING_TO_DO if there is none, and another answer if there is no room for it.
static blk_result undo_one(bk_vim_window *window, bool is_redo) {
    blk_document *document = window->buffer->document;
    blk_answer answer = {.size = sizeof(answer)};
    const uint64_t before = bk_vim_version(window);
    const uint32_t last_before = bk_vim_row_last(window);
    const uint32_t used = window->vim->scratch.used;
    undo_step step = undo_look(window, is_redo);
    bk_vim_marks_undo marks;
    BK_ASSERT(window->buffer->windows > 0);
    bk_vim_marks_undo_open(window, &marks);
    const blk_result done = is_redo ? blk_document_redo(document, &answer)
                                    : blk_document_undo(document, &answer);
    bk_vim_letters_moved(window->vim); // Also if it is refused.
    if (done == BLK_NOTHING_TO_DO) return done;
    bk_vim_room_said(window, done, &answer);
    if (done != BLK_OK) return done;
    bk_vim_undo_second_now(window, answer.tag);
    if (!is_redo) undo_place(window, &step);
    const bool is_known = step.saved != BK_VIM_NOWHERE;
    undo_changes changes = undo_follow(window, is_known ? &step.old : NULL, step.is_down);
    const bool has_lines = changes.mark_first != BK_VIM_NOWHERE;
    if (has_lines && changes.mark_first > last_before)
        changes.mark_first = last_before; // As Vim starts there.
    changes.is_near = changes.is_near || (is_known && step.is_around);
    undo_cursor(window, &changes, is_redo);
    window->version = bk_vim_version(window);
    bk_vim_last_line_wrote(window, before);
    bk_vim_follow_others(window, before);
    bk_vim_marks_undo_done(window, &marks, answer.tag);
    if (step.has_followers) bk_vim_followers_go(window, &step.followers);
    bk_vim_marks_undo_area(window, &marks);
    undo_marks(window, &changes);
    // After the others went with the text: it takes the place of the last one.
    bk_vim_changes_add(
        window, bk_vim_mark_place(window, &window->buffer->specials[BK_VIM_MARK_CHANGE]), 0);
    bk_vim_scratch_return(&window->vim->scratch, used);
    bk_vim_change_again(window); // What a line of commands, or a macro, does after it.
    window->change_is_undone = window->change_depth > 0;
    window->has_typed_cursor = false;
    BK_ASSERT(window->version != before);
    return BLK_OK;
}

bool bk_vim_undo(bk_vim_window *window, uint32_t count, bool is_redo, bool rings) {
    BK_ASSERT(count > 0);
    BK_ASSERT(window->change_depth == 0 || window->vim->frames_count > 0);
    for (uint32_t left = count; left > 0; left -= 1) {
        const bk_vim_room_undo room = bk_vim_room_ask_undo(window, is_redo);
        if (room == BK_VIM_UNDO_LATER) return undo_later(window, left, is_redo, rings);
        if (room == BK_VIM_UNDO_WAITS) return false;
        (void)bk_vim_want(window); // The one of the cursor where it is now.
        // Going back to another text is a jump, as Neovim does since 0.13.
        uint32_t tag = 0;
        const bool has_step = blk_document_undo_tag(
                                  window->buffer->document, is_redo ? 1U : 0U, &tag) == BLK_OK;
        if (has_step) bk_vim_jump_add(window, window->cursor);
        const blk_result done = undo_one(window, is_redo);
        if (!rings) window->wants_again = false; // Only `u` and CTRL-R measure it again.
        if (done == BLK_OK) continue;
        if (done != BLK_NOTHING_TO_DO) return false;
        bk_vim_say(window, BK_VIM_SAYS,
            is_redo ? BK_VIM_TEXT("Already at newest change")
                    : BK_VIM_TEXT("Already at oldest change"));
        if (rings) window->wants_again = true; // In a shorter line it is the column of now.
        return !rings;
    }
    return true;
}

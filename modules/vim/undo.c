// Undo and redo, and where they leave the cursor: `u_undoredo` of Vim.
#define BLK_UNSTABLE
#include "vim/operators.h"

#include "base/assert.h"

#include "blinky.h"
#include "vim/edits.h"
#include "vim/events.h"
#include "vim/follow.h"
#include "vim/jumps.h"
#include "vim/key.h"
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

typedef struct undo_changes {
    uint32_t row_first; // Of all the places that changed.
    uint32_t place;     // The one that was given, moved with them.
} undo_changes;

/// Goes through what the last undo or redo changed.
static undo_changes undo_follow(const bk_vim_window *window, uint32_t place) {
    const blk_document *document = window->buffer->document;
    BK_ASSERT(document != NULL);
    undo_changes all = {.row_first = BK_VIM_NOWHERE, .place = place};
    int64_t moved = place;
    blk_change changes[CHANGES_AT_ONCE];
    uint32_t first = 0;
    uint32_t count = 1;
    while (first < count) {
        count = blk_document_changes_from(document, first, changes, CHANGES_AT_ONCE);
        const uint32_t here = count - first < CHANGES_AT_ONCE ? count - first : CHANGES_AT_ONCE;
        for (uint32_t index = 0; index < here; index += 1) {
            const blk_change *change = &changes[index];
            if (change->start.line < all.row_first) all.row_first = (uint32_t)change->start.line;
            if (moved <= (int64_t)change->start.byte) continue;
            if (moved >= (int64_t)change->end_old.byte) {
                moved += (int64_t)change->end_new.byte - (int64_t)change->end_old.byte;
            } else {
                moved = (int64_t)change->start.byte;
            }
        }
        if (here == 0) break;
        first += here;
    }
    BK_ASSERT(moved >= 0);
    all.place = (uint32_t)moved;
    return all;
}

/// The cursor goes where it was before the step, or where the step starts if nobody knows.
static void undo_cursor(bk_vim_window *window, uint32_t saved, bool is_redo) {
    const uint32_t old = saved != BK_VIM_NOWHERE ? saved : window->cursor;
    const undo_changes changes = undo_follow(window, old);
    if (saved != BK_VIM_NOWHERE) {
        // The place is of the text before the step, which is the one of now after an undo.
        const uint32_t place = is_redo ? changes.place : old;
        window->cursor = bk_vim_byte_on_letter(window, bk_vim_place_of(window, place));
    } else {
        const uint32_t last = bk_vim_row_last(window);
        const uint32_t row = changes.row_first < last ? changes.row_first : last;
        const uint32_t want = bk_vim_want(window);
        window->cursor = bk_vim_line_start(window, row) + bk_vim_line_column(window, row, want);
        BK_ASSERT(row <= last);
    }
    window->wants_again = true;
    BK_ASSERT(window->cursor <= bk_vim_size(window));
    // `. is the start of the first line, whatever the letter that changed.
    const uint32_t last = bk_vim_row_last(window);
    const uint32_t row = changes.row_first < last ? changes.row_first : last;
    bk_vim_mark_set(
        window, &window->buffer->specials[BK_VIM_MARK_CHANGE], bk_vim_line_start(window, row));
}

/// The marks that go with the lines that the next step moves. False if there are none.
static bool undo_followers(bk_vim_window *window, bool is_redo, bk_vim_followers *followers) {
    const blk_document *document = window->buffer->document;
    uint32_t tag = 0;
    bk_vim_lines_moved moved = {0};
    BK_ASSERT(document != NULL);
    if (blk_document_undo_tag(document, is_redo ? 1U : 0U, &tag) != BLK_OK) return false;
    if (!bk_vim_moved_of(window, tag, is_redo, &moved)) return false;
    BK_ASSERT(moved.bytes > 0);
    if (bk_vim_followers_find(window, &moved, followers)) return true;
    window->vim->scratch.is_full = false; // The step goes without them.
    return false;
}

/// The steps that are left are another command, as if somebody typed it.
static bool undo_later(bk_vim_window *window, uint32_t left, bool is_redo) {
    uint32_t keys[11] = {0};
    uint32_t first = sizeof(keys) / sizeof(keys[0]);
    uint32_t number = left;
    BK_ASSERT(left > 0);
    first -= 1;
    keys[first] = is_redo ? BK_VIM_CTRL('r') : (uint32_t)'u';
    while (number > 0) {
        first -= 1;
        keys[first] = (uint32_t)'0' + (number % 10U);
        number /= 10U;
    }
    BK_ASSERT(keys[first] != '0');
    return bk_vim_stuff(window->vim, keys + first, (sizeof(keys) / sizeof(keys[0])) - first, false);
}

bool bk_vim_undo(bk_vim_window *window, uint32_t count, bool is_redo) {
    BK_ASSERT(count > 0);
    BK_ASSERT(window->change_depth == 0 || window->vim->frames_count > 0);
    blk_document *document = window->buffer->document;
    for (uint32_t left = count; left > 0; left -= 1) {
        const bk_vim_room_undo room = bk_vim_room_ask_undo(window, is_redo);
        if (room == BK_VIM_UNDO_LATER) return undo_later(window, left, is_redo);
        if (room == BK_VIM_UNDO_WAITS) return false;
        (void)bk_vim_want(window); // The one of the cursor where it is now.
        blk_answer answer = {.size = sizeof(answer)};
        const uint64_t before = bk_vim_version(window);
        bk_vim_followers followers = {0};
        const uint32_t used = window->vim->scratch.used;
        const bool has_followers = undo_followers(window, is_redo, &followers);
        bk_vim_marks_undo marks;
        bk_vim_marks_undo_open(window, &marks);
        const blk_result done = is_redo ? blk_document_redo(document, &answer)
                                        : blk_document_undo(document, &answer);
        bk_vim_letters_moved(window->vim); // Also if it is refused.
        if (done != BLK_OK && done != BLK_NOTHING_TO_DO) {
            bk_vim_room_said(window, done, &answer);
            return false;
        }
        if (done != BLK_OK) {
            bk_vim_say(window, BK_VIM_SAYS,
                is_redo ? BK_VIM_TEXT("Already at newest change")
                        : BK_VIM_TEXT("Already at oldest change"));
            window->wants_again = true; // In a shorter line the column is the one of now.
            break;
        }
        undo_cursor(window, bk_vim_undo_cursor_of(window, answer.tag), is_redo);
        bk_vim_room_said(window, done, &answer);
        window->version = bk_vim_version(window);
        bk_vim_follow_others(window, before);
        bk_vim_marks_undo_done(window, &marks, answer.tag);
        if (has_followers) bk_vim_followers_go(window, &followers);
        bk_vim_scratch_return(&window->vim->scratch, used);
        bk_vim_change_again(window); // What a line of commands, or a macro, does after it.
    }
    return true;
}

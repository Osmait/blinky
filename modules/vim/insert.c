#define BLK_UNSTABLE
#include "vim/insert.h"

#include "base/assert.h"
#include "base/memory.h"
#include "base/seen.h"

#include "vim/changes.h"
#include "vim/comments.h"
#include "vim/edits.h"
#include "vim/events.h"
#include "vim/ex.h"
#include "vim/folds.h"
#include "vim/indents.h"
#include "vim/insert_pairs.h"
#include "vim/insert_parts.h"
#include "vim/insert_places.h"
#include "vim/kept.h"
#include "vim/key.h"
#include "vim/last_line.h"
#include "vim/lines.h"
#include "vim/mappings.h"
#include "vim/near.h"
#include "vim/notation.h"
#include "vim/operators.h"
#include "vim/options.h"
#include "vim/pending.h"
#include "vim/room.h"
#include "vim/run.h"
#include "vim/scratch.h"
#include "vim/structs.h"
#include "vim/typeahead.h"
#include "vim/walk.h"

#include <stdbool.h>
#include <stdint.h>

#define PAGE_ROWS 20U // CTRL-F of Insert mode, which knows nothing about the screen.

/// Also in an editor that is read-only, for an insert that goes on after a CTRL-O.
static void insert_open(
    bk_vim_window *window, bk_vim_insert_kind kind, uint32_t count, bool replaces) {
    bk_vim_insert *insert = &window->insert;
    BK_ASSERT(window->change_depth > 0);
    BK_ASSERT(window->cursor <= bk_vim_size(window));
    bk_vim_insert_alone(window);
    insert->kind = kind;
    insert->rows_columns = 0;
    insert->count = count;
    insert->count_want = BK_VIM_NOWHERE;
    insert->raw.size = 0;
    bk_vim_replaced_forget(insert);
    insert->start = window->cursor;
    insert->start_typed = window->cursor;
    insert->start_first = window->cursor;
    insert->indent_row = BK_VIM_NOWHERE;
    insert->left_row = BK_VIM_NOWHERE;
    insert->indent_next = BK_VIM_NOWHERE;
    insert->key_last = 0;
    // One that `.` does after CTRL-O is still its command, but not a `c`, which is another insert.
    const bool is_change = kind == BK_VIM_INSERT_CHANGE || kind == BK_VIM_INSERT_BLOCK_CHANGE;
    if (is_change || window->vim->typeahead.count <= insert->one_command_keys) {
        insert->one_command = 0;
    }
    insert->has_changed = false;
    insert->has_kept_line = false;
    insert->has_space = false;
    insert->is_first_kept = false;
    insert->is_literal = false;
    insert->is_pasting = false;
    insert->prefix = 0;
    insert->completes = 0;
    insert->paste = BK_VIM_PASTE_NONE;
    insert->is_repeating = false;
    insert->has_moved = false;
    insert->has_jumped = false;
    insert->has_parts = false;
    insert->is_raw_full = false;
    insert->has_left_block = false;
    insert->is_long = bk_vim_insert_is_long(window);
    insert->is_whole = false;
    insert->unbroken_version = 0;
    insert->apart = 0;
    insert->apart_after = 0;
    window->mode = replaces ? BK_VIM_REPLACE : BK_VIM_INSERT;
}

bool bk_vim_insert_open(
    bk_vim_window *window, bk_vim_insert_kind kind, uint32_t count, bool replaces) {
    BK_ASSERT(window->change_depth > 0);
    BK_ASSERT(count > 0);
    if (!bk_vim_room_may_write(window)) return false;
    insert_open(window, kind, count, replaces);
    return true;
}

bool bk_vim_insert_open_rows(bk_vim_window *window, bk_vim_insert_kind kind, uint32_t count,
    const bk_vim_insert_rows *rows) {
    struct blk_vim *vim = window->vim;
    BK_ASSERT(rows->main < rows->count);
    if (rows->count > vim->block_places_max) {
        vim->scratch.is_full = true;
        return false;
    }
    // Another window that writes in a block goes on only where its cursor is.
    if (vim->block_window != 0) bk_vim_insert_alone(&vim->windows[vim->block_window - 1U]);
    window->cursor = rows->places[rows->main];
    if (!bk_vim_insert_open(window, kind, count, false)) return false;
    bk_memory_copy(vim->block_places, rows->places, (uint64_t)rows->count * sizeof(uint32_t));
    window->insert.block_count = rows->count;
    window->insert.block_main = rows->main;
    vim->block_window = window->id;
    BK_ASSERT(window->insert.block_count > 0);
    return true;
}

/// A line break with its indentation, where a line ends. After a closed fold, a line before the
/// next one.
static bool insert_new_line(bk_vim_window *window, uint32_t row) {
    const bool is_next = bk_vim_fold_ends(window, row);
    const uint32_t at = is_next ? bk_vim_line_next(window, row) : bk_vim_line_end(window, row);
    BK_ASSERT(window->change_depth > 0);
    BK_ASSERT(at <= bk_vim_size(window));
    bk_vim_build build = bk_vim_build_open(&window->vim->scratch);
    if (!is_next) bk_vim_build_letter(&build, '\n');
    const bk_vim_place end = {.row = row, .column = bk_vim_line_size(window, row)};
    const bk_vim_comment comment = bk_vim_option_formats(window, 'o')
                                       ? bk_vim_comment_next(window, end, &build)
                                       : BK_VIM_COMMENT_NONE;
    if (comment == BK_VIM_COMMENT_NONE && window->buffer->options.indents) {
        bk_vim_build_add(&build, bk_vim_indent_break(window, end));
    }
    const uint32_t size = build.size;
    if (is_next) bk_vim_build_letter(&build, '\n');
    if (!bk_vim_change_lines(window, at, bk_vim_build_text(&build), !is_next)) return false;
    window->cursor = at + size;
    bk_vim_last_line_forget(window);
    return true;
}

bool bk_vim_insert_open_line(bk_vim_window *window, bool is_below, uint32_t count) {
    const uint32_t row = bk_vim_place_of(window, window->cursor).row;
    BK_ASSERT(count > 0);
    if (is_below) {
        if (!insert_new_line(window, row)) return false;
    } else {
        // Before the line, so that the first row that changes is its own: undo goes there.
        const uint32_t start = bk_vim_line_start(window, row);
        bk_vim_build build = bk_vim_build_open(&window->vim->scratch);
        const bool goes_on = bk_vim_option_formats(window, 'o') &&
                             bk_vim_comment_above(window, row, &build);
        if (!goes_on && window->buffer->options.indents) {
            bk_vim_build_add(&build, bk_vim_indent_above(window, row));
        }
        const uint32_t size = build.size;
        bk_vim_build_letter(&build, '\n');
        if (!bk_vim_change_lines(window, start, bk_vim_build_text(&build), false)) return false;
        window->cursor = start + size;
        bk_vim_last_line_forget(window);
    }
    const bk_vim_insert_kind kind = is_below ? BK_VIM_INSERT_BELOW : BK_VIM_INSERT_ABOVE;
    if (!bk_vim_insert_open(window, kind, count, false)) return false;
    const bk_vim_place at = bk_vim_place_of(window, window->cursor);
    window->insert.start = window->cursor - at.column;
    window->insert.start_first = window->insert.start;
    // Also with no blanks in it, as CTRL-T may give it some.
    if (window->buffer->options.indents || at.column > 0) window->insert.indent_row = at.row;
    BK_ASSERT(window->insert.start <= window->cursor);
    return true;
}

/// One part of the repetition: a line for `o`, or a key.
static bool insert_repeat_step(bk_vim_window *window, bk_vim_frame *frame) {
    bk_vim_insert *insert = &window->insert;
    const bool opens = insert->kind == BK_VIM_INSERT_BELOW || insert->kind == BK_VIM_INSERT_ABOVE;
    BK_ASSERT(insert->is_repeating);
    BK_ASSERT(frame->line_at <= frame->keys_count);
    bool is_known = false;
    if (opens && !frame->has_started) { // Another line is an Enter, as in Vim.
        frame->has_started = true;
        insert->is_literal = false;
        insert->paste = BK_VIM_PASTE_NONE;
        return bk_vim_insert_act(window, BK_VIM_KEY_ENTER, &is_known);
    }
    if (frame->line_at == frame->keys_count) {
        frame->line_at = 0;
        frame->has_started = false;
        frame->lines_count -= 1;
        return true;
    }
    const uint32_t key = frame->keys[frame->line_at];
    frame->line_at += 1;
    if (!bk_vim_run_spend(window)) return false;
    if (bk_vim_key_is_paste(key)) {
        bk_vim_insert_paste(window, key == BK_VIM_KEY_PASTE_START);
        BK_SEEN(VIM_PASTE_AGAIN);
        return true;
    }
    if (insert->is_literal) return bk_vim_insert_literal(window, key);
    if (insert->paste != BK_VIM_PASTE_NONE) return bk_vim_insert_register(window, key);
    return bk_vim_insert_act(window, key, &is_known);
}

/// The keys of the insert, to type them again for its count. False if it does not have to.
static bool insert_repeat_open(bk_vim_window *window, bk_vim_frame *frame) {
    bk_vim_insert *insert = &window->insert;
    const uint32_t count = insert->count;
    // Without a key, `o` and `O` still open their lines.
    const bool opens = insert->kind == BK_VIM_INSERT_BELOW || insert->kind == BK_VIM_INSERT_ABOVE;
    BK_ASSERT(!insert->is_repeating);
    insert->count = 1;
    if (count <= 1 || (insert->raw.size == 0 && !opens) || insert->is_raw_full) return false;
    bk_vim_keys keys = bk_vim_keys_open(&window->vim->scratch);
    bk_vim_raw_read(bk_vim_kept_text(&insert->raw), &keys);
    *frame = (bk_vim_frame){.kind = BK_VIM_FRAME_REPEAT,
        .keys = keys.all,
        .keys_count = keys.count,
        .lines_count = count - 1U};
    BK_ASSERT(frame->lines_count > 0);
    return true;
}

/// All of it at once, where nobody can wait: a command closes the insert.
static bool insert_repeat(bk_vim_window *window) {
    bk_vim_frame frame = {.kind = BK_VIM_FRAME_REPEAT};
    BK_ASSERT(window->change_depth > 0);
    const bool was_full = window->insert.count > 1 && window->insert.is_raw_full;
    if (!insert_repeat_open(window, &frame)) return !was_full;
    bool is_good = !window->vim->scratch.is_full;
    window->insert.is_repeating = true;
    while (is_good && frame.lines_count > 0) {
        const uint32_t used = window->vim->scratch.used;
        bk_vim_pairs_hear(window);
        is_good = insert_repeat_step(window, &frame);
        bk_vim_scratch_return(&window->vim->scratch, used); // What the key built is of nobody now.
    }
    window->insert.is_repeating = false;
    BK_ASSERT(window->insert.count == 1);
    return is_good;
}

/// Takes the blanks at the end of a line out, which are all of it, or go after the sign of a
/// comment. Where they were.
static uint32_t insert_drop_blanks(bk_vim_window *window, uint32_t row) {
    bk_vim_near line = bk_vim_near_open(window, row);
    uint32_t from = line.size;
    BK_ASSERT(window->change_depth > 0);
    BK_ASSERT(row <= bk_vim_row_last(window));
    while (from > 0 && bk_vim_near_is_blank(&line, from - 1U)) from -= 1;
    const uint32_t start = line.start + from;
    const uint32_t end = line.start + line.size;
    if (from == line.size || !bk_vim_change(window, start, end, (bk_vim_text){0})) return end;
    return start;
}

/// The blanks from there on went away: where the cursor is, and where the insert started, go with
/// their letters.
static void insert_places_gone(bk_vim_window *window, uint32_t start, uint32_t gone) {
    bk_vim_insert *insert = &window->insert;
    uint32_t *const places[] = {
        &window->cursor, &insert->start, &insert->start_typed, &insert->start_first};
    BK_ASSERT(start <= bk_vim_size(window));
    for (uint32_t index = 0; index < sizeof(places) / sizeof(places[0]); index += 1) {
        const uint32_t place = *places[index];
        if (place > start) *places[index] = place - start > gone ? place - gone : start;
    }
    BK_ASSERT(window->cursor <= bk_vim_size(window));
}

/// Whether nothing is after the blanks of a line that nobody typed, before the cursor.
static bool insert_has_none(const bk_vim_window *window, bk_vim_place at) {
    const uint32_t size = bk_vim_line_size(window, at.row);
    BK_ASSERT(at.column <= size);
    BK_ASSERT(at.row <= bk_vim_row_last(window));
    return at.column == size || bk_vim_first_letter(window, at.row) == size;
}

/// The indentation that nobody typed after goes away.
static void insert_drop_indent(bk_vim_window *window) {
    const uint32_t row = window->insert.indent_row;
    const bk_vim_place at = bk_vim_place_of(window, window->cursor);
    BK_ASSERT(window->change_depth > 0);
    window->insert.indent_row = BK_VIM_NOWHERE;
    if (row != at.row || !insert_has_none(window, at)) return;
    // Nobody typed it, so `U` does not give it back.
    const bool has_kept_line = window->insert.has_kept_line;
    window->insert.has_kept_line = true;
    const uint32_t end = bk_vim_line_end(window, row);
    const uint32_t start = insert_drop_blanks(window, row);
    window->insert.has_kept_line = has_kept_line;
    insert_places_gone(window, start, end - start);
}

void bk_vim_insert_indent_goes(bk_vim_window *window) {
    bk_vim_insert *insert = &window->insert;
    BK_ASSERT(window->cursor <= bk_vim_size(window));
    BK_ASSERT(window->buffer != NULL);
    if (insert->indent_row == BK_VIM_NOWHERE) return;
    insert->indent_row = bk_vim_place_of(window, window->cursor).row;
}

/// The one of the line that a click left, before a key that writes `bytes`. It goes in the step of
/// undo of its line. False if there is no room for it and the key.
static bool insert_drop_left(bk_vim_window *window, uint32_t bytes) {
    bk_vim_insert *insert = &window->insert;
    const uint32_t row = insert->left_row;
    BK_ASSERT(window->change_depth > 0);
    insert->left_row = BK_VIM_NOWHERE;
    if (row == BK_VIM_NOWHERE || insert->left_version != bk_vim_version(window)) return true;
    BK_ASSERT(row != bk_vim_place_of(window, window->cursor).row);
    // The key only waits for room before its first edit, and this one goes before the others.
    if (!bk_vim_room_ask(window, 1, bytes)) return false;
    const uint32_t tag = window->change_tag;
    const bool has_edits = window->change_has_edits;
    const uint32_t end = bk_vim_line_end(window, row);
    window->change_tag = insert->left_tag;
    window->change_has_edits = true;
    const uint32_t start = insert_drop_blanks(window, row);
    const uint32_t gone = end - start;
    window->change_tag = tag;
    window->change_has_edits = has_edits;
    insert_places_gone(window, start, gone);
    uint32_t *cursor = &window->change_cursor;
    if (*cursor > start) *cursor = *cursor - start > gone ? *cursor - gone : start;
    return !window->vim->scratch.is_full;
}

static void insert_keep_last(bk_vim_window *window) {
    struct blk_vim *vim = window->vim;
    // A part of it would be a text that nobody typed.
    const bool is_lost = window->insert.is_raw_full;
    vim->has_insert_last = !is_lost;
    vim->lost_insert_last = is_lost;
    BK_ASSERT(vim->insert_last.room >= window->insert.raw.room);
    const bool is_kept = bk_vim_kept_set(
        &vim->insert_last, is_lost ? (bk_vim_text){0} : bk_vim_kept_text(&window->insert.raw));
    BK_ASSERT(is_kept);
}

/// `[ and `] of an insert: where it started, and the cursor. The ones of a block that is not
/// changed end in its last row.
static void insert_marks(const bk_vim_window *window) {
    const bk_vim_insert *insert = &window->insert;
    const uint32_t start = insert->start < window->cursor ? insert->start : window->cursor;
    uint32_t end = window->cursor;
    BK_ASSERT(window->cursor <= bk_vim_size(window));
    if (insert->block_count > 0 && insert->kind != BK_VIM_INSERT_BLOCK_CHANGE) {
        BK_ASSERT(window->vim->block_window == window->id);
        end = window->vim->block_places[insert->block_count - 1U];
    }
    bk_vim_change_marks(window, start, end > start ? end : start);
}

/// `. is the last letter that was typed, or where the last line break went in. The other rows of a
/// block come after it, and then it is in the first one of those.
static void insert_mark_change(bk_vim_window *window) {
    const uint32_t key = window->insert.key_last;
    const bool deletes = key == BK_VIM_KEY_BACKSPACE || key == BK_VIM_CTRL('h') ||
                         key == BK_VIM_CTRL('w') || key == BK_VIM_CTRL('u') ||
                         key == BK_VIM_KEY_DELETE;
    const bk_vim_place at = bk_vim_place_of(window, window->cursor);
    const bool is_break = key == BK_VIM_KEY_ENTER || key == BK_VIM_CTRL('m') ||
                          key == BK_VIM_CTRL('j');
    BK_ASSERT(window->change_depth > 0);
    if (window->insert.block_count > 1 && window->cursor > window->insert.start_first) {
        // In Vim the letters make the place of `g;`, in the first row, and the rows below take it
        // to the second one. So it is not the one of an older change in that row, which stays
        // (#806).
        const uint32_t before = at.column > 0 ? bk_vim_letter_before(window, at) : 0U;
        const uint32_t typed = window->cursor - at.column + before;
        bk_vim_changes_add(window, typed, window->change_tag);
        window->change_mark = bk_vim_line_next(window, at.row);
        return;
    }
    if (key == BK_VIM_CTRL('t') || key == BK_VIM_CTRL('d')) {
        window->change_mark = window->cursor - at.column;
    } else if (is_break && at.row > 0) {
        window->change_mark = bk_vim_line_end(window, at.row - 1U);
    } else if (at.column > 0 && !deletes) {
        window->change_mark = window->cursor - at.column + bk_vim_letter_before(window, at);
    } else {
        window->change_mark = window->cursor;
    }
    BK_ASSERT(window->change_mark <= window->cursor);
}

/// Ends the insert. After CTRL-O the cursor only goes back from the end of the line. False if the
/// count could not be done, and it ended anyway.
static bool insert_end(bk_vim_window *window, bool is_one_command) {
    bk_vim_insert *insert = &window->insert;
    BK_ASSERT(window->mode == BK_VIM_INSERT || window->mode == BK_VIM_REPLACE);
    insert->is_repeating = false;
    const bool is_block = insert->kind == BK_VIM_INSERT_BLOCK ||
                          insert->kind == BK_VIM_INSERT_BLOCK_END ||
                          insert->kind == BK_VIM_INSERT_BLOCK_CHANGE;
    (void)insert_drop_left(window, 0);
    const bool is_good = insert_repeat(window);
    const uint32_t written = window->cursor;
    if (insert->indent_row != BK_VIM_NOWHERE) {
        window->want = bk_vim_columns_at(window, bk_vim_place_of(window, written));
    }
    insert_drop_indent(window);
    // The column that `j` wants stays after an indentation that goes away.
    window->wants_again = window->cursor == written;
    if (insert->one_command_at_end) { // Of an insert around this one, which goes on here then.
        const bk_vim_place end = bk_vim_place_of(window, window->cursor);
        if (end.column == bk_vim_line_size(window, end.row)) insert->one_command_row = end.row;
    }
    const bool waits = insert->rows_waiting > 0;
    const bool is_live = insert->block_count > 0;
    const bool are_rows_good = bk_vim_insert_rows_end(window);
    // Whether something is left of what was typed in a block. An app that wrote ends its rows too.
    const bool has_text = waits     ? insert->block_count > 0
                          : is_live ? window->cursor > insert->start_first
                                    : true;
    // Not after a cursor key with nothing typed since then.
    // A key that wrote nothing after a cursor key leaves what was typed before it, as in Vim.
    const bool has_none = insert->has_parts && insert->raw.size == 0;
    if (!insert->has_moved && !has_none) insert_keep_last(window);
    if (!insert->has_moved || insert->block_count > 0) insert_marks(window);
    if (!insert->has_moved) insert_mark_change(window);
    bk_vim_mark_set(window, &window->buffer->specials[BK_VIM_MARK_INSERT], window->cursor);
    bk_vim_insert_alone(window);
    window->mode = BK_VIM_NORMAL;
    // With the cursor before it, an insert before the block started there.
    const bool is_before = insert->kind == BK_VIM_INSERT_BLOCK &&
                           insert->start < insert->block_origin;
    const bk_vim_place origin = bk_vim_place_of(
        window, is_before ? insert->start : insert->block_origin);
    bk_vim_place at = bk_vim_place_of(window, window->cursor);
    // It goes back to the corner of the block, but not from another line nor with nothing typed.
    const bool goes_back = is_block && insert->kind != BK_VIM_INSERT_BLOCK_CHANGE && has_text &&
                           !insert->has_left_block;
    if (goes_back && at.row == origin.row) {
        window->cursor = bk_vim_byte_on_letter(window, origin);
    } else {
        const uint32_t size = bk_vim_line_size(window, at.row);
        if (at.column > 0 && (!is_one_command || at.column >= size)) {
            at.column = bk_vim_letter_before(window, at);
        }
        window->cursor = bk_vim_byte_on_letter(window, at);
    }
    bk_vim_change_end(window);
    // `.` after CTRL-O does the change of before this insert.
    insert->one_command_repeats = is_one_command && bk_vim_repeat_is_of(window);
    if (insert->one_command_repeats) window->vim->is_repeat_recording = false;
    bk_vim_repeat_keep(window);
    // An insert that `.` typed after CTRL-O took no end of a line away: it went back a letter.
    if (!is_one_command) insert->one_command_version = bk_vim_version(window);
    BK_ASSERT(window->mode == BK_VIM_NORMAL);
    return is_good && are_rows_good;
}

bool bk_vim_insert_close(bk_vim_window *window) {
    BK_ASSERT(window->vim != NULL);
    BK_ASSERT(window->change_depth > 0);
    // Nobody typed the Escape, and `.` has to leave the insert too.
    bk_vim_repeat_key(window, BK_VIM_KEY_ESCAPE);
    return insert_end(window, false);
}

void bk_vim_insert_leave(bk_vim_window *window) {
    BK_ASSERT(window->mode == BK_VIM_INSERT || window->mode == BK_VIM_REPLACE);
    window->insert.count = 1;
    (void)bk_vim_insert_close(window);
    BK_ASSERT(window->mode == BK_VIM_NORMAL);
}

/// Escape. The keys are typed again for the count, one by one, and then it ends.
static bool insert_escape(bk_vim_window *window) {
    bk_vim_frame frame = {.kind = BK_VIM_FRAME_REPEAT};
    const uint32_t count = window->insert.count;
    BK_ASSERT(count > 0);
    BK_ASSERT(window->change_depth > 0);
    if (window->insert.is_raw_full || !insert_repeat_open(window, &frame)) {
        window->insert.count = count;
        return insert_end(window, false);
    }
    if (window->vim->scratch.is_full || !bk_vim_frame_push(window, &frame)) {
        (void)insert_end(window, false);
        return false;
    }
    window->insert.is_repeating = true;
    return true;
}

bk_vim_progress bk_vim_insert_again(bk_vim_window *window, bk_vim_frame *frame) {
    BK_ASSERT(frame->kind == BK_VIM_FRAME_REPEAT);
    BK_ASSERT(window->insert.is_repeating);
    const bool is_last = frame->lines_count == 0;
    const bool is_good = is_last || insert_repeat_step(window, frame);
    if (is_good && !is_last) return BK_VIM_STEP_AGAIN;
    window->insert.is_repeating = false;
    const bool is_done = insert_end(window, false);
    return is_good && is_done ? BK_VIM_STEP_ENDS : BK_VIM_STEP_FAILS;
}

/// From here on a command is done, and then the insert goes on.
static void insert_wait_command(bk_vim_window *window, uint32_t step) {
    bk_vim_insert *insert = &window->insert;
    BK_ASSERT(insert->one_command == 0);
    BK_ASSERT(step == 1 || step == 2);
    insert->one_command = step;
    insert->one_command_frames = window->vim->frames_count;
    insert->one_command_keys = UINT32_MAX;
    insert->one_command_place = BK_VIM_NOWHERE;
    insert->one_command_version = bk_vim_version(window);
}

/// CTRL-O: one command of Normal mode, and back.
static bool insert_one_command(bk_vim_window *window) {
    bk_vim_insert *insert = &window->insert;
    const bk_vim_place at = bk_vim_place_of(window, window->cursor);
    BK_ASSERT(insert->one_command == 0);
    insert->one_command_at_end = at.column >= bk_vim_line_size(window, at.row);
    insert->one_command_row = at.row;
    insert->one_command_replaces = window->mode == BK_VIM_REPLACE;
    insert->count = 1;
    // The command wants the column of the insert, and not the one of the last letter, where the
    // cursor is only for it. If nothing was typed, it is the one that there was.
    const bool is_old = insert->has_moved && !window->wants_again;
    const uint32_t column = is_old ? window->want : bk_vim_columns_at(window, at);
    const bool is_good = insert_end(window, true);
    if (window->wants_again) window->want = column;
    window->wants_again = false;
    insert_wait_command(window, 1);
    BK_ASSERT(window->mode == BK_VIM_NORMAL);
    return is_good;
}

void bk_vim_insert_after_macro(bk_vim_window *window, bool replaces) {
    BK_ASSERT(window->buffer != NULL);
    if (window->mode == BK_VIM_INSERT || window->mode == BK_VIM_REPLACE) return;
    // The macro ended in half a command. One that waits for a letter takes this key as if it was
    // that letter, which is of nothing, and the insert does not go on. An operator, a count or a
    // `q` only goes away.
    const bool waits_letter = window->pending.await != BK_VIM_AWAIT_NONE &&
                              window->pending.letter_for != 'q';
    if (window->mode != BK_VIM_COMMAND_LINE) bk_vim_pending_clear(window);
    if (waits_letter && window->mode != BK_VIM_COMMAND_LINE) return;
    if (window->insert.one_command == 0) {
        insert_wait_command(window, 2);
        BK_SEEN(VIM_MACRO_IN_INSERT);
        window->insert.one_command_replaces = replaces;
    }
    // Or else the macro ended in a CTRL-O of its own insert. As in Vim, that one goes on, and
    // nobody waits for its command.
    BK_ASSERT(window->insert.one_command == 2);
    // The end of the line that `$` wanted was for the macro.
    if (window->mode == BK_VIM_NORMAL) window->wants_again = true;
}

void bk_vim_insert_goes_on(bk_vim_window *window, uint32_t place) {
    bk_vim_insert *insert = &window->insert;
    BK_ASSERT(place <= bk_vim_size(window));
    BK_ASSERT(insert->one_command <= 2);
    if (insert->one_command == 0 || window->vim->frames_count > insert->one_command_frames) return;
    insert->one_command_place = place;
}

void bk_vim_insert_command_waits(bk_vim_window *window) {
    bk_vim_insert *insert = &window->insert;
    BK_ASSERT(insert->one_command <= 2);
    // Also in the middle of a `:normal`, whose frame has the rest of what it was.
    const bool has_row = insert->one_command_at_end &&
                         insert->one_command_row <= bk_vim_row_last(window);
    insert->one_command_start = has_row ? bk_vim_line_start(window, insert->one_command_row)
                                        : BK_VIM_NOWHERE;
    BK_ASSERT(!has_row || insert->one_command_start <= bk_vim_size(window));
}

void bk_vim_insert_command_goes(bk_vim_window *window, uint32_t start) {
    BK_ASSERT(window->insert.one_command_start != BK_VIM_NOWHERE);
    BK_ASSERT(start <= bk_vim_size(window));
    window->insert.one_command_start = start;
    window->insert.one_command_row = bk_vim_place_of(window, start).row;
}

void bk_vim_insert_command_leave(bk_vim_window *window, bk_vim_frame *frame) {
    bk_vim_insert *insert = &window->insert;
    BK_ASSERT(insert->one_command <= 2);
    BK_ASSERT(frame->window == window->id);
    frame->one_command = insert->one_command;
    frame->one_command_frames = insert->one_command_frames;
    frame->one_command_keys = insert->one_command_keys;
    frame->one_command_replaces = insert->one_command_replaces;
    insert->one_command = 0;
}

void bk_vim_insert_command_back(bk_vim_window *window, const bk_vim_frame *frame) {
    bk_vim_insert *insert = &window->insert;
    BK_ASSERT(frame->one_command <= 2);
    BK_ASSERT(frame->window == window->id);
    if (frame->one_command != 0) BK_SEEN(VIM_NORMAL_IN_INSERT);
    insert->one_command = frame->one_command;
    insert->one_command_frames = frame->one_command_frames;
    insert->one_command_keys = frame->one_command_keys;
    insert->one_command_replaces = frame->one_command_replaces;
    insert->one_command_place = BK_VIM_NOWHERE;
    // Its keys left the cursor on a letter, whatever they took away.
    insert->one_command_version = bk_vim_version(window);
}

/// Whether the command took away the end of the line of the cursor.
static bool insert_lost_end(const bk_vim_window *window, uint32_t row) {
    if (window->insert.one_command_version == bk_vim_version(window)) return false;
    const uint32_t start = bk_vim_mark_place(window, &window->buffer->specials[BK_VIM_MARK_START]);
    BK_ASSERT(row <= bk_vim_row_last(window));
    BK_ASSERT(start == BK_VIM_NOWHERE || start <= bk_vim_size(window));
    return start == bk_vim_line_start(window, row) + bk_vim_line_size(window, row);
}

/// The cursor goes after the last letter again, if it was there, the command was `$` or it took
/// away all that there was after it. The place that it gives is where the insert starts for its
/// first key: as in Vim, before that letter only if the command left the cursor on it.
static uint32_t insert_go_after(bk_vim_window *window) {
    const bk_vim_insert *insert = &window->insert;
    if (insert->one_command_place != BK_VIM_NOWHERE) {
        window->cursor = insert->one_command_place;
        window->wants_again = true;
    }
    const bk_vim_place at = bk_vim_place_of(window, window->cursor);
    const uint32_t size = bk_vim_line_size(window, at.row);
    BK_ASSERT(at.column <= size);
    // It is in the insert again, where a tab counts from its first column.
    if (window->wants_again) window->want = bk_vim_columns_at(window, at);
    window->wants_again = false;
    const uint32_t place = window->cursor;
    const bool was_there = insert->one_command_at_end && at.row == insert->one_command_row;
    if (at.column >= size) return place;
    const bool has_lost_end = insert_lost_end(window, at.row);
    const bool is_past = window->want > bk_vim_columns_at(window, at);
    if (!was_there && !is_past && !has_lost_end) return place;
    if (bk_vim_letter_after(window, at) != size) return place;
    window->cursor += size - at.column;
    if (has_lost_end) window->wants_again = true; // For Vim it was there all the time.
    BK_ASSERT(window->cursor <= bk_vim_size(window));
    // What a command that did not move the cursor wants is the end where it was before CTRL-O.
    const bool wants_end = is_past && (!was_there || window->want == BK_VIM_COLUMN_MAX);
    return wants_end || has_lost_end ? window->cursor : place;
}

/// Without another change, the insert before a CTRL-O is still what `.` does.
static void insert_command_repeats(bk_vim_window *window) {
    struct blk_vim *vim = window->vim;
    BK_ASSERT(window->mode == BK_VIM_NORMAL);
    BK_ASSERT(vim->repeat_next.count <= vim->repeat_next.max);
    const bool is_own = vim->repeat_window == window->id;
    if (!window->insert.one_command_repeats || !is_own || vim->repeat_next.count == 0) return;
    vim->is_repeat_recording = true;
    bk_vim_repeat_key(window, BK_VIM_KEY_ESCAPE);
    bk_vim_repeat_keep(window);
}

void bk_vim_insert_leave_command(bk_vim_window *window) {
    BK_ASSERT(window->mode == BK_VIM_NORMAL);
    BK_ASSERT(window->insert.one_command <= 2);
    if (window->insert.one_command != 0) insert_command_repeats(window);
    window->insert.one_command = 0;
}

void bk_vim_insert_go(bk_vim_window *window, bk_vim_window *next) {
    const bk_vim_insert *insert = &window->insert;
    const bool is_open = window->mode == BK_VIM_INSERT || window->mode == BK_VIM_REPLACE;
    const bool replaces = is_open ? window->mode == BK_VIM_REPLACE : insert->one_command_replaces;
    const uint32_t frames = is_open ? window->vim->frames_count : insert->one_command_frames;
    const uint32_t keys = is_open ? UINT32_MAX : insert->one_command_keys;
    const bool goes_on = is_open || insert->one_command != 0;
    BK_ASSERT(next->mode == BK_VIM_NORMAL);
    BK_ASSERT(next->insert.one_command == 0);
    if (is_open) bk_vim_insert_leave(window);
    if (window->mode == BK_VIM_NORMAL) bk_vim_insert_leave_command(window);
    if (!goes_on) return;
    insert_wait_command(next, 2);
    next->insert.one_command_frames = frames;
    next->insert.one_command_keys = keys;
    next->insert.one_command_replaces = replaces;
    next->insert.one_command_at_end = false;
    next->wants_again = true; // The end of a line that a `$` wanted there was for `j`.
}

void bk_vim_insert_after_command(bk_vim_window *window) {
    bk_vim_insert *insert = &window->insert;
    BK_ASSERT(insert->one_command <= 2);
    if (insert->one_command == 0) return;
    if (insert->one_command == 1) { // It is the key CTRL-O itself.
        insert->one_command = 2;
        return;
    }
    // `.` types the keys of its change, and an insert of them may have a count.
    if (window->vim->typeahead.count > insert->one_command_keys || insert->is_repeating) return;
    if (window->mode == BK_VIM_INSERT || window->mode == BK_VIM_REPLACE) {
        insert->one_command = 0; // The command started another insert.
        insert->one_command_at_end = false;
        return;
    }
    const bk_vim_pending *pending = &window->pending;
    const bool is_waiting = pending->keys_count > 0 || pending->await != BK_VIM_AWAIT_NONE ||
                            pending->op != BK_VIM_OP_NONE || window->has_slash ||
                            window->vim->blocked.number != 0 ||
                            window->vim->frames_count > insert->one_command_frames;
    if (window->mode != BK_VIM_NORMAL || is_waiting) return;
    const uint32_t place = insert_go_after(window);
    insert_command_repeats(window);
    bk_vim_change_begin(window);
    insert_open(window, BK_VIM_INSERT_PLAIN, 1, insert->one_command_replaces);
    insert->one_command_at_end = false;
    insert->start_first = place;
    insert->has_moved = true;
    insert->has_parts = true;
    BK_ASSERT(window->change_depth > 0);
}

/// Up and down, one line or a page. False if there is nowhere to go.
static bool insert_move_rows(bk_vim_window *window, bk_vim_place *at, uint32_t rows, bool is_up) {
    const uint32_t last = bk_vim_row_last(window);
    BK_ASSERT(rows > 0);
    BK_ASSERT(at->row <= last);
    if (is_up ? at->row == 0 : at->row == last) return false;
    if (!window->insert.has_moved) window->wants_again = true; // Typing moved the cursor.
    const uint32_t counted = window->insert.count_want;
    if (counted != BK_VIM_NOWHERE) {
        window->want = counted;
        window->wants_again = false;
    }
    const uint32_t want = bk_vim_want(window);
    if (is_up) {
        at->row = at->row > rows ? at->row - rows : 0;
    } else {
        at->row = last - at->row > rows ? at->row + rows : last;
    }
    at->column = bk_vim_column_byte(window, at->row, want, true);
    return true;
}

/// CTRL-G `j` and `k`: one line, in the column where the insert started. The one that Up and Down
/// want stays.
static bool insert_move_start(bk_vim_window *window, bk_vim_place *at, bool is_up) {
    const bk_vim_insert *insert = &window->insert;
    const uint32_t start = insert->has_moved ? insert->start_typed : insert->start;
    BK_ASSERT(start <= bk_vim_size(window));
    if (!insert_move_rows(window, at, 1, is_up)) return false;
    const uint32_t column = bk_vim_columns_at(window, bk_vim_place_of(window, start));
    at->column = bk_vim_column_byte(window, at->row, column, true);
    BK_ASSERT(at->column <= bk_vim_line_size(window, at->row));
    return true;
}

static bool insert_move_word(bk_vim_window *window, bk_vim_place *at, bool is_left) {
    BK_ASSERT(at->row <= bk_vim_row_last(window));
    BK_ASSERT(window->buffer != NULL);
    if (is_left ? window->cursor == 0 : window->cursor >= bk_vim_size(window)) return false;
    bk_vim_walk walk = bk_vim_walk_open(window, *at, false);
    if (is_left) {
        (void)bk_vim_word_before(&walk, 1, false);
    } else if (!bk_vim_word_next(&walk, 1, false)) {
        walk.at.row = bk_vim_row_last(window);
        walk.at.column = bk_vim_line_size(window, walk.at.row);
    }
    *at = walk.at;
    return true;
}

/// Left and right, one letter. `'whichwrap'` says if they go to another line.
static bool insert_move_letter(bk_vim_window *window, bk_vim_place *at, bool is_left) {
    const uint32_t size = bk_vim_line_size(window, at->row);
    const uint32_t wraps = window->vim->options.wraps;
    BK_ASSERT(at->column <= size);
    if (is_left && at->column > 0) {
        at->column = bk_vim_letter_before(window, *at);
    } else if (!is_left && at->column < size) {
        at->column = bk_vim_letter_after(window, *at);
    } else if (is_left && (wraps & BK_VIM_WRAP_INSERT_LEFT) != 0 && at->row > 0) {
        at->row -= 1;
        at->column = bk_vim_line_size(window, at->row);
    } else if (!is_left && (wraps & BK_VIM_WRAP_INSERT_RIGHT) != 0 &&
               at->row < bk_vim_row_last(window)) {
        at->row += 1;
        at->column = 0;
    } else {
        return false;
    }
    BK_ASSERT(at->column <= bk_vim_line_size(window, at->row));
    return true;
}

/// Where a cursor key goes. False if it stays.
static bool insert_move_place(bk_vim_window *window, uint32_t key, bk_vim_place *at) {
    const uint32_t code = bk_vim_key_code(key);
    BK_ASSERT(code >= BK_VIM_KEY_HOME);
    BK_ASSERT(code <= BK_VIM_KEY_DOWN);
    BK_ASSERT(at->row <= bk_vim_row_last(window));
    const bool is_far = (key & BK_VIM_CONTROL) != 0;
    if (is_far && (code == BK_VIM_KEY_UP || code == BK_VIM_KEY_DOWN)) {
        return insert_move_start(window, at, code == BK_VIM_KEY_UP);
    }
    switch (code) {
    case BK_VIM_KEY_HOME:
        *at = (bk_vim_place){.row = is_far ? 0 : at->row};
        return true;
    case BK_VIM_KEY_END:
        if (is_far) at->row = bk_vim_row_last(window);
        at->column = bk_vim_line_size(window, at->row);
        return true;
    case BK_VIM_KEY_UP: // With Shift they are the keys of a page.
        return insert_move_rows(window, at, key == code ? 1U : PAGE_ROWS, true);
    case BK_VIM_KEY_DOWN:
        return insert_move_rows(window, at, key == code ? 1U : PAGE_ROWS, false);
    case BK_VIM_KEY_PAGE_UP:
        return insert_move_rows(window, at, PAGE_ROWS, true);
    case BK_VIM_KEY_PAGE_DOWN:
        return insert_move_rows(window, at, PAGE_ROWS, false);
    default:
        break;
    }
    const bool is_left = code == BK_VIM_KEY_LEFT;
    if (key != code) return insert_move_word(window, at, is_left);
    return insert_move_letter(window, at, is_left);
}

static bool insert_is_move(uint32_t key) {
    const uint32_t code = bk_vim_key_code(key);
    const uint32_t modifiers = key & BK_VIM_MODIFIERS;
    BK_ASSERT(modifiers <= BK_VIM_MODIFIERS);
    BK_ASSERT(code <= BK_VIM_CODE_MASK);
    const bool is_side = code == BK_VIM_KEY_LEFT || code == BK_VIM_KEY_RIGHT;
    const bool is_up_or_down = code == BK_VIM_KEY_UP || code == BK_VIM_KEY_DOWN;
    if (modifiers == 0) return code >= BK_VIM_KEY_HOME && code <= BK_VIM_KEY_DOWN;
    if (is_up_or_down) return modifiers == BK_VIM_SHIFT;
    const bool is_end = code == BK_VIM_KEY_HOME || code == BK_VIM_KEY_END;
    return (is_side || is_end) && (modifiers == BK_VIM_SHIFT || modifiers == BK_VIM_CONTROL);
}

/// Whether `.` types a cursor key again. A page is of the lines that were seen, and the ends of the
/// text are a jump.
static bool insert_is_repeated(uint32_t key) {
    const uint32_t code = bk_vim_key_code(key);
    const uint32_t modifiers = key & BK_VIM_MODIFIERS;
    BK_ASSERT(code >= BK_VIM_KEY_HOME);
    BK_ASSERT(code <= BK_VIM_KEY_DOWN);
    if (code == BK_VIM_KEY_PAGE_UP || code == BK_VIM_KEY_PAGE_DOWN) return false;
    if (code == BK_VIM_KEY_HOME || code == BK_VIM_KEY_END) return modifiers != BK_VIM_CONTROL;
    const bool is_row = code == BK_VIM_KEY_UP || code == BK_VIM_KEY_DOWN;
    return !is_row || modifiers != BK_VIM_SHIFT;
}

/// The cursor goes to another place, with a key or a click, which is BK_VIM_NOWHERE. It ends a step
/// of undo. If `.` does not go there, what was inserted until now is what it does.
static void insert_go(bk_vim_window *window, uint32_t place, uint32_t key) {
    bk_vim_insert *insert = &window->insert;
    const bool ends_places = window->ends_places_step;
    BK_ASSERT(window->change_depth > 0);
    BK_ASSERT(place <= bk_vim_size(window));
    // Nobody but the editor moved it. A click before it still ends the step.
    insert->has_jumped = window->wrote_places && (!insert->has_moved || insert->has_jumped);
    if (!insert->has_moved) {
        insert_keep_last(window);
        insert_marks(window);
        insert_mark_change(window);
        insert->start_typed = insert->start;
    }
    bk_vim_change_end(window);
    if (key != BK_VIM_NOWHERE && insert_is_repeated(key)) {
        const uint32_t code = bk_vim_key_code(key);
        const bool is_row = code == BK_VIM_KEY_UP || code == BK_VIM_KEY_DOWN;
        if (is_row && key != code) bk_vim_repeat_key(window, BK_VIM_CTRL('g'));
        bk_vim_repeat_key(window, is_row ? code : key);
    } else {
        bk_vim_repeat_key(window, BK_VIM_KEY_ESCAPE);
        bk_vim_repeat_keep(window);
    }
    window->cursor = place;
    bk_vim_change_begin(window);
    if (insert->has_jumped) window->ends_places_step = ends_places;
    if (insert->rows_waiting == 0) bk_vim_insert_alone(window);
    insert->start = window->cursor;
    insert->raw.size = 0;
    insert->is_raw_full = false;
    insert->has_space = false;
    bk_vim_replaced_forget(insert);
    insert->count = 1;
    insert->count_want = BK_VIM_NOWHERE;
    insert->has_moved = true;
    insert->has_parts = true;
    insert->is_literal = false;
    insert->paste = BK_VIM_PASTE_NONE;
    insert->indent_row = BK_VIM_NOWHERE;
}

void bk_vim_insert_click(bk_vim_window *window, uint32_t place) {
    bk_vim_insert *insert = &window->insert;
    const bk_vim_place at = bk_vim_place_of(window, window->cursor);
    BK_ASSERT(place <= bk_vim_size(window));
    BK_ASSERT(window->change_depth > 0);
    // The key after CTRL-R or CTRL-V that waits for an answer is done again, and still as that.
    const bk_vim_blocked *blocked = &window->vim->blocked;
    const bool waits = blocked->number != 0 && blocked->window == window->id;
    const bk_vim_paste paste = waits ? insert->paste : BK_VIM_PASTE_NONE;
    const bool is_literal = waits && insert->is_literal;
    if (insert->indent_row == at.row && insert_has_none(window, at)) {
        insert->left_row = at.row;
        insert->left_tag = window->change_tag;
        insert->left_version = bk_vim_version(window);
    }
    insert_go(window, place, BK_VIM_NOWHERE);
    insert->paste = paste;
    insert->is_literal = is_literal;
    // The cursor is there again, so the blanks are of who clicks.
    if (insert->left_row == bk_vim_place_of(window, place).row) insert->left_row = BK_VIM_NOWHERE;
}

/// The rows of a block before a cursor key. False if there is no room.
static bool insert_move_rows_end(bk_vim_window *window, uint32_t row) {
    const bool leaves = row != bk_vim_place_of(window, window->cursor).row;
    BK_ASSERT(row <= bk_vim_row_last(window));
    BK_ASSERT(window->change_depth > 0);
    if (!leaves || window->insert.kind != BK_VIM_INSERT_BLOCK_CHANGE) {
        return bk_vim_insert_rows_wait(window, 0);
    }
    // A change of a block has its text in all the rows, also if the cursor goes to another line.
    if (!bk_vim_insert_rows_end(window)) return false;
    bk_vim_insert_alone(window);
    return true;
}

/// A cursor key of Insert mode. Up and Down with Control are the ones of CTRL-G, and nobody types
/// them so.
static bool insert_move(bk_vim_window *window, uint32_t key) {
    bk_vim_place at = bk_vim_place_of(window, window->cursor);
    BK_ASSERT(bk_vim_key_code(key) >= BK_VIM_KEY_HOME);
    if (!insert_move_place(window, key, &at)) return true;
    if (window->insert.block_count > 0 || window->insert.rows_waiting > 0) {
        if (!insert_move_rows_end(window, at.row)) return false;
        at = bk_vim_place_of(window, window->cursor);
        (void)insert_move_place(window, key, &at); // The other lines are not as they were.
    }
    const uint32_t code = bk_vim_key_code(key);
    const bool is_row = code == BK_VIM_KEY_UP || code == BK_VIM_KEY_DOWN ||
                        code == BK_VIM_KEY_PAGE_UP || code == BK_VIM_KEY_PAGE_DOWN;
    const bool is_end = code == BK_VIM_KEY_HOME || code == BK_VIM_KEY_END;
    const bool leaves = at.row != bk_vim_place_of(window, window->cursor).row;
    if (is_row || (leaves && is_end)) insert_drop_indent(window);
    insert_go(window, bk_vim_byte_of(window, at), key);
    if (!is_row) window->wants_again = code != BK_VIM_KEY_END;
    if (code == BK_VIM_KEY_END) window->want = BK_VIM_COLUMN_MAX;
    BK_ASSERT(window->change_depth > 0);
    return true;
}

/// The first key after a cursor key is done, and it was typed at `place`. CTRL-W and CTRL-U stop
/// there from now on, but not if it is after where they stopped and something was typed before.
/// That key itself still goes by the place of before.
static void insert_starts_at(bk_vim_window *window, uint32_t place, bool had_changed) {
    bk_vim_insert *insert = &window->insert;
    BK_ASSERT(place != BK_VIM_NOWHERE);
    BK_ASSERT(insert->start_first != BK_VIM_NOWHERE);
    if (had_changed && place > insert->start_first) {
        insert->is_first_kept = true;
    } else {
        insert->start_first = place;
    }
}

/// For `.`, what is typed from here on is another insert.
static void insert_record_again(bk_vim_window *window) {
    BK_ASSERT(window->change_depth > 0);
    bk_vim_repeat_open(window);
    bk_vim_repeat_key(window, 'i');
    BK_ASSERT(window->vim->repeat_next.count == 1);
}

/// Typing after a cursor key. For `.` it is another insert if it does not type that key, and also
/// after a change in another window.
static void insert_start_again(bk_vim_window *window) {
    BK_ASSERT(!window->insert.is_repeating);
    const bool is_lost = window->vim->repeat_window != window->id;
    if (!window->insert.has_moved) {
        if (is_lost) insert_record_again(window);
        return;
    }
    window->insert.has_moved = false;
    window->insert.has_jumped = false;
    window->insert.is_long = bk_vim_insert_is_long(window);
    // In another line, nothing more goes to the rows of a block.
    const uint32_t row = bk_vim_place_of(window, window->cursor).row;
    if (window->insert.rows_waiting > 0 && row != window->insert.rows_first) {
        bk_vim_insert_alone(window);
    }
    if (window->insert.rows_waiting > 0 && !window->insert.has_changed)
        bk_vim_insert_rows_go(window);
    if (!bk_vim_repeat_is_of(window)) insert_record_again(window);
}

/// Whether a key after CTRL-X asks for one of its ways to complete, or to scroll. The app may have
/// one for CTRL-N and CTRL-P, which are the same alone.
static bool insert_completes(uint32_t key) {
    static const uint8_t letters[] = "defikloqrstuvxyz]";
    BK_ASSERT(key != BK_VIM_KEY_NOTHING);
    if (key == 's' || key == BK_VIM_KEY_TAB) return true;
    for (uint32_t index = 0; index + 1U < sizeof(letters); index += 1) {
        if (key == BK_VIM_CTRL(letters[index])) return true;
    }
    return false;
}

/// CTRL-G and CTRL-K take the keys after them, also where they do nothing here, so that no one of
/// those is written.
static bool insert_prefixed(bk_vim_window *window, uint32_t key) {
    bk_vim_insert *insert = &window->insert;
    const uint32_t prefix = insert->prefix;
    BK_ASSERT(insert->prefix_left > 0);
    insert->prefix_left -= 1U;
    const bool is_left = key == BK_VIM_KEY_ESCAPE || key == BK_VIM_CTRL('c');
    if (is_left || insert->prefix_left == 0) insert->prefix = 0;
    if (is_left || insert->prefix != 0) return true;
    if (prefix == BK_VIM_CTRL('x')) { // What a macro types after it goes on.
        insert->completes = key == 's' ? 0U : key;
        bk_vim_fail(window, BK_VIM_TEXT("CTRL-X is not here"), (bk_vim_text){0});
        return true;
    }
    if (prefix == BK_VIM_CTRL('k')) {
        bk_vim_fail(window, BK_VIM_TEXT("CTRL-K is not here"), (bk_vim_text){0});
        return false;
    }
    BK_ASSERT(prefix == BK_VIM_CTRL('g'));
    if (key == 'u') { // What is typed from here on is another step of undo.
        bk_vim_change_again(window);
        insert->start = window->cursor;
        return true;
    }
    const bool is_up = key == 'k' || key == BK_VIM_CTRL('k') || key == BK_VIM_KEY_UP;
    if (is_up || key == 'j' || key == BK_VIM_CTRL('j') || key == BK_VIM_KEY_DOWN) {
        insert->key_last = 0;
        const uint32_t code = is_up ? BK_VIM_KEY_UP : BK_VIM_KEY_DOWN;
        return insert_move(window, BK_VIM_CONTROL | code);
    }
    bk_vim_fail(window, BK_VIM_TEXT("CTRL-G is only here with u, j and k"), (bk_vim_text){0});
    return key == 'U';
}

void bk_vim_insert_go_on(bk_vim_window *window) {
    const bool had_moved = window->insert.has_moved;
    const bool had_changed = window->insert.has_changed;
    BK_ASSERT(window->change_depth > 0);
    if (had_moved) bk_vim_change_again(window); // A key that is done again has not done it.
    insert_start_again(window);
    if (had_moved) insert_starts_at(window, window->cursor, had_changed);
    BK_ASSERT(!window->insert.has_moved);
}

bool bk_vim_insert_key(bk_vim_window *window, uint32_t key, bool is_typed) {
    bk_vim_insert *insert = &window->insert;
    BK_ASSERT(window->mode == BK_VIM_INSERT || window->mode == BK_VIM_REPLACE);
    BK_ASSERT(window->change_depth > 0);
    if (bk_vim_key_is_paste(key)) { // Also after a CTRL-V that the text ends with.
        bk_vim_insert_paste(window, key == BK_VIM_KEY_PASTE_START);
        return true;
    }
    if (is_typed) insert->is_pasting = false; // A paste that failed has no end.
    bk_vim_message_pass(window);
    if (!insert_drop_left(window, 0)) return false;
    if (insert->has_moved && (insert->is_literal || insert->paste != BK_VIM_PASTE_NONE)) {
        BK_SEEN(VIM_CLICK_WHILE_WAITING);
        bk_vim_insert_go_on(window);
    }
    if (insert->is_literal) window->keeps_selections = false; // It is written once.
    if (insert->is_literal) return bk_vim_insert_literal(window, key);
    if (insert->paste != BK_VIM_PASTE_NONE) return bk_vim_insert_register(window, key);
    if (insert->prefix == BK_VIM_CTRL('x') && !insert_completes(key)) insert->prefix = 0;
    if (insert->prefix != 0) return insert_prefixed(window, key);
    if (key == insert->completes) return true;
    insert->completes = 0;
    if (bk_vim_map_is_forgotten(&window->vim->mappings, BK_VIM_MAP_INSERT, key)) {
        window->is_unhandled = is_typed;
        return true;
    }
    bool is_done = false;
    const bool has_room = bk_vim_places_key(window, key, &is_done);
    if (is_done) return has_room;
    if (key == BK_VIM_KEY_ESCAPE || key == BK_VIM_CTRL('[') || key == BK_VIM_CTRL('c')) {
        bk_vim_repeat_key(window, BK_VIM_KEY_ESCAPE);
        return insert_escape(window);
    }
    if (insert_is_move(key)) {
        const bool is_good = insert_move(window, key);
        insert->key_last = 0; // Until here it says where `. is.
        return is_good;
    }
    if (key == BK_VIM_CTRL('o')) return insert_one_command(window); // It types nothing.
    if (bk_vim_insert_is_idle(window, key)) return true;
    if (key == BK_VIM_KEY_INSERT && insert->has_moved) { // Nothing is typed yet.
        window->mode = window->mode == BK_VIM_INSERT ? BK_VIM_REPLACE : BK_VIM_INSERT;
        return true;
    }
    if (key == BK_VIM_CTRL('g') || key == BK_VIM_CTRL('k') || key == BK_VIM_CTRL('x')) {
        insert->prefix = key;
        insert->prefix_left = key == BK_VIM_CTRL('k') ? 2 : 1;
        return true;
    }
    const bool had_moved = insert->has_moved;
    const bool had_changed = insert->has_changed;
    const uint32_t place = window->cursor;
    insert_start_again(window);
    bool is_known = false;
    const bk_vim_rows_before before = bk_vim_insert_rows_before(window);
    const bool is_good = bk_vim_insert_act(window, key, &is_known);
    if (is_good) bk_vim_insert_rows_follow(window, key, before);
    if (!is_known && is_typed) window->is_unhandled = true;
    if (had_moved && is_good) insert_starts_at(window, place, had_changed);
    return is_good;
}

bool bk_vim_insert_text(bk_vim_window *window, bk_vim_text text) {
    BK_ASSERT(window->mode == BK_VIM_INSERT || window->mode == BK_VIM_REPLACE);
    BK_ASSERT(window->change_depth > 0);
    bk_vim_message_pass(window);
    if (!insert_drop_left(window, text.size)) return false;
    bool is_done = false;
    const bool has_room = bk_vim_places_text(window, text, &is_done);
    if (is_done) return has_room;
    const bool had_moved = window->insert.has_moved;
    const bool had_changed = window->insert.has_changed;
    const uint32_t place = window->cursor;
    insert_start_again(window);
    window->insert.key_last = 0;
    bk_vim_insert_paste(window, true);
    if (bk_vim_repeat_is_of(window)) bk_vim_record_text(&window->vim->repeat_next, text);
    bk_vim_insert_raw_text(window, text);
    bk_vim_insert_paste(window, false);
    window->insert.has_changed = true;
    if (bk_vim_text_count(text, ' ') > 0) window->insert.has_space = true;
    if (!bk_vim_insert_put(window, text)) return false;
    if (had_moved) insert_starts_at(window, place, had_changed);
    return true;
}

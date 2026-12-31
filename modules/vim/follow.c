#define BLK_UNSTABLE
#include "vim/follow.h"
#include "vim/area_keys.h"

#include "base/assert.h"
#include "base/seen.h"

#include "blinky.h"
#include "blinky_vim.h"
#include "vim/edits.h"
#include "vim/events.h"
#include "vim/insert.h"
#include "vim/insert_parts.h"
#include "vim/insert_places.h"
#include "vim/jumps.h"
#include "vim/kept.h"
#include "vim/key.h"
#include "vim/last_line.h"
#include "vim/lines.h"
#include "vim/notation.h"
#include "vim/pending.h"
#include "vim/run.h"
#include "vim/scratch.h"
#include "vim/structs.h"
#include "vim/typeahead.h"
#include "vim/visual.h"

#include <stdbool.h>
#include <stddef.h>
#include <stdint.h>

#define CHANGES_AT_ONCE 32U
#define ROWS_SHOWN_MAX 10000U // Of a block. A larger one shows only the row of the cursor.
#define HASH_START 14695981039346656037ULL
#define HASH_STEP 1099511628211ULL

static uint64_t follow_change(const blk_change *change, uint64_t place, bool goes_after) {
    const uint64_t start = change->start.byte;
    const uint64_t end = change->end_old.byte;
    BK_ASSERT(start <= end);
    BK_ASSERT(change->end_new.byte >= start);
    if (place < start || (place == start && !goes_after)) return place;
    if (place < end) return start;
    return place - end + change->end_new.byte;
}

/// Where a place is after the last changes of the document, from the one number `first` on.
static uint32_t follow_place(
    const blk_document *document, uint32_t first, uint32_t place, bool goes_after) {
    blk_change changes[CHANGES_AT_ONCE];
    uint64_t moved = place;
    uint32_t at = first;
    uint32_t count = blk_document_changes_from(document, at, changes, CHANGES_AT_ONCE);
    BK_ASSERT(first <= count);
    while (at < count) {
        const uint32_t here = count - at < CHANGES_AT_ONCE ? count - at : CHANGES_AT_ONCE;
        for (uint32_t index = 0; index < here; index += 1) {
            moved = follow_change(&changes[index], moved, goes_after);
        }
        at += here;
        if (at < count) {
            count = blk_document_changes_from(document, at, changes, CHANGES_AT_ONCE);
        }
    }
    BK_ASSERT(moved < BK_VIM_NOWHERE);
    return (uint32_t)moved;
}

/// How many of the letters that went away before the cursor are of what `.` does again.
static uint64_t follow_recorded(bk_vim_insert *insert, uint64_t gone) {
    const uint64_t after = gone < insert->apart_after ? gone : insert->apart_after;
    insert->apart_after -= (uint32_t)after;
    const uint64_t apart = gone - after < insert->apart ? gone - after : insert->apart;
    insert->apart -= (uint32_t)apart;
    BK_ASSERT(after + apart <= gone);
    return gone - apart;
}

/// What was typed goes away with a change of the app, and `.` deletes it too.
static void follow_gone(bk_vim_window *window, const blk_change *change) {
    const uint64_t gone = follow_recorded(
        &window->insert, change->end_old.point - change->start.point);
    BK_ASSERT(change->start.byte <= change->end_old.byte);
    BK_ASSERT(gone <= change->end_old.point);
    for (uint64_t letter = 0; letter < gone; letter += 1) {
        bk_vim_repeat_key(window, BK_VIM_KEY_BACKSPACE);
    }
}

/// The letters from a place to the cursor were not typed, and `.` does not have them.
static void follow_apart(bk_vim_window *window, uint64_t start, uint64_t cursor) {
    const blk_text *text = blk_document_text(window->buffer->document);
    blk_place from = {0};
    blk_place to = {0};
    bk_vim_insert *insert = &window->insert;
    BK_ASSERT(cursor <= bk_vim_size(window));
    // Inside of a place of another snippet, what is before is of that one, or was typed. How much
    // of each is not kept, and `.` takes away no letter that it did not write.
    const bool is_inside = insert->apart > 0 && bk_vim_places_are_open(window);
    insert->apart = is_inside ? UINT32_MAX : 0;
    insert->apart_after = 0;
    if (is_inside || start >= cursor) return;
    if (blk_text_place(text, start, &from) != BLK_OK) return;
    if (blk_text_place(text, cursor, &to) != BLK_OK) return;
    BK_ASSERT(from.point < to.point);
    insert->apart = (uint32_t)(to.point - from.point);
}

/// What the app wrote just before the cursor of an insert, as a proposal, is also of the change
/// that `.` does again. The bracket that it closed is after the one of the editor, and is not, nor
/// is a snippet that goes on after it.
static void follow_record(bk_vim_window *window, uint32_t editor_cursor) {
    const blk_document *document = window->buffer->document;
    struct blk_vim *vim = window->vim;
    BK_ASSERT(window->mode == BK_VIM_INSERT || window->mode == BK_VIM_REPLACE);
    BK_ASSERT(document != NULL);
    const uint32_t count = blk_document_changes(document, NULL, 0);
    uint64_t cursor = window->cursor;
    for (uint32_t index = 0; index < count && index < CHANGES_AT_ONCE; index += 1) {
        blk_change change = {0};
        (void)blk_document_changes_from(document, index, &change, 1);
        const uint32_t end = follow_place(
            document, index + 1U, (uint32_t)change.end_new.byte, false);
        if (change.end_old.byte != cursor) {
            cursor = follow_change(&change, cursor, false);
            continue;
        }
        follow_gone(window, &change);
        if (end > editor_cursor) { // All that is written from there on is of the snippet.
            cursor = change.start.byte;
            continue;
        }
        const uint32_t start = follow_place(
            document, index + 1U, (uint32_t)change.start.byte, true);
        if (start < end) bk_vim_record_text(&vim->repeat_next, bk_vim_copy(window, start, end));
        if (window->insert.apart > 0) {
            window->insert.apart_after += (uint32_t)(change.end_new.point - change.start.point);
        }
        cursor = change.end_new.byte;
    }
    if (cursor != editor_cursor) follow_apart(window, cursor, editor_cursor);
}

/// Whether the last changes are of who types in a window of this text: a proposal, or a snippet,
/// that goes up to the cursor of an insert and leaves it after its start. The cursor stays before
/// what another person writes there.
static bool follow_is_accepted(const bk_vim_window *window) {
    const blk_document *document = window->buffer->document;
    const bool inserts = window->mode == BK_VIM_INSERT || window->mode == BK_VIM_REPLACE;
    if (!inserts || blk_document_changes_since(document) != window->version) return false;
    blk_selection now = {0};
    (void)blk_editor_selections(window->editor, &now, 1);
    const uint32_t count = blk_document_changes(document, NULL, 0);
    uint64_t cursor = window->cursor;
    for (uint32_t index = 0; index < count; index += 1) {
        blk_change change = {0};
        (void)blk_document_changes_from(document, index, &change, 1);
        if (change.end_old.byte == cursor && change.end_new.byte > change.start.byte) {
            const uint32_t start = (uint32_t)change.start.byte;
            if (now.cursor > follow_place(document, index + 1U, start, false)) return true;
        }
        cursor = follow_change(&change, cursor, false);
    }
    BK_ASSERT(cursor <= bk_vim_size(window));
    return false;
}

/// The line that `U` puts back, before the windows know where their places are now.
static void follow_last_line(bk_vim_window *window) {
    const struct blk_vim *vim = window->vim;
    const bk_vim_last_line *last = &window->buffer->last_line;
    bool is_accepted = window->wrote_places;
    BK_ASSERT(vim->windows_max > 0);
    // Also a window that opened after the change, and saw none, has to know it.
    if (!last->is_known || last->version == bk_vim_version(window)) return;
    // It may be another window that somebody types in, and this one the first that is told.
    for (uint32_t index = 0; index < vim->windows_max && !is_accepted; index += 1) {
        const bk_vim_window *other = &vim->windows[index];
        is_accepted = other->buffer == window->buffer && follow_is_accepted(other);
    }
    bk_vim_last_line_follow(window, is_accepted);
}

/// What Replace mode took away goes with the letters that are in its place.
static void follow_replaced(bk_vim_window *window) {
    const blk_document *document = window->buffer->document;
    bk_vim_insert *insert = &window->insert;
    const uint32_t count = blk_document_changes(document, NULL, 0);
    BK_ASSERT(insert->replaced_bytes <= insert->replaced_end);
    for (uint32_t index = 0; index < count && insert->replaced_count > 0; index += 1) {
        blk_change change = {0};
        (void)blk_document_changes_from(document, index, &change, 1);
        BK_ASSERT(change.start.byte <= change.end_new.byte);
        bk_vim_replaced_move(insert, change.start.byte, change.end_old.byte,
            change.end_new.byte - change.start.byte);
    }
}

/// What a change of somebody else ends, also where its places are known.
static void follow_forget(bk_vim_window *window) {
    BK_ASSERT(window->insert.block_count == 0 || window->vim->block_window == window->id);
    bk_vim_insert_alone(window); // Also the rows that wait for the end of the insert.
    window->is_screen_known = false;
    if (window->mode == BK_VIM_COMMAND_LINE && window->line_mode == BK_VIM_NORMAL) {
        // It goes back there when the line closes, and in Normal mode that is on a letter.
        const bk_vim_place origin = bk_vim_place_of(window, window->line.origin);
        window->line.origin = bk_vim_byte_on_letter(window, origin);
    }
    bk_vim_run_forget_question(window); // Its match may not be there.
    BK_ASSERT(window->insert.block_count == 0);
}

/// The places of a command that is not done yet, which it knows by their lines.
static void follow_waiting(bk_vim_window *window) {
    const blk_document *document = window->buffer->document;
    bk_vim_held *held = &window->held;
    const bk_vim_insert *insert = &window->insert;
    BK_ASSERT(document != NULL);
    BK_ASSERT(insert->one_command <= 2);
    if (held->is_held && held->from_byte != BK_VIM_NOWHERE) {
        BK_SEEN(VIM_KEY_HELD);
        held->from_byte = follow_place(document, 0, held->from_byte, true);
        held->from = bk_vim_place_of(window, held->from_byte);
    }
    if (insert->one_command_start != BK_VIM_NOWHERE) {
        const uint32_t start = follow_place(document, 0, insert->one_command_start, true);
        bk_vim_insert_command_goes(window, start);
    }
}

void bk_vim_window_places(bk_vim_window *window, uint32_t *places[BK_VIM_PLACES]) {
    uint32_t *const all[] = {&window->cursor, &window->anchor, &window->insert.start,
        &window->insert.start_typed, &window->insert.start_first, &window->insert.block_origin,
        &window->line.origin, &window->confirm.origin, &window->confirm.last,
        &window->confirm.first, &window->typed_cursor};
    _Static_assert(sizeof(all) / sizeof(all[0]) == BK_VIM_PLACES, "all of them have a place");
    BK_ASSERT(window->buffer != NULL);
    for (uint32_t index = 0; index < BK_VIM_PLACES; index += 1) {
        BK_ASSERT(all[index] != NULL);
        places[index] = all[index];
    }
}

/// The places of a window after the last changes of its text. `is_app`: the app wrote it, or
/// another person, and not a key in another window.
static void follow_text(bk_vim_window *window, bool is_app) {
    const blk_document *document = window->buffer->document;
    BK_ASSERT(document != NULL);
    BK_ASSERT(window->id > 0);
    uint32_t *places[BK_VIM_PLACES];
    bk_vim_window_places(window, places);
    for (uint32_t index = 0; index < BK_VIM_PLACES; index += 1) {
        // What goes before the letters of the area is not in it. In Normal mode the cursor is on a
        // letter and stays there, as `fix_cursor_cols` of Neovim does.
        const bool is_on_letter = bk_vim_is_visual(window->mode) ||
                                  (is_app && window->mode == BK_VIM_NORMAL);
        const bool goes_after = index < BK_VIM_PLACES_AREA && is_on_letter;
        *places[index] = follow_place(document, 0, *places[index], goes_after);
    }
    bk_vim_surround *surround = &window->surround;
    surround->start = follow_place(document, 0, surround->start, true);
    surround->end = follow_place(document, 0, surround->end, false);
    // The bytes of a command that waits are of when a call ended, and are taken again when this one
    // does. What its own keys write moves no line of it, as in Vim.
    if (!window->wrote_places) follow_waiting(window);
    follow_replaced(window);
    follow_forget(window);
}

/// The text changed more than once, and the document only knows the last time. The selection of the
/// editor went with all of them, so the other places go there.
static void follow_lost(bk_vim_window *window, uint32_t cursor) {
    uint32_t *places[BK_VIM_PLACES];
    BK_ASSERT(cursor <= bk_vim_size(window));
    bk_vim_window_places(window, places);
    for (uint32_t index = BK_VIM_PLACES_AREA; index < BK_VIM_PLACES; index += 1) {
        *places[index] = cursor;
    }
    if (!bk_vim_is_visual(window->mode)) {
        // A command line that opened from Visual mode goes back to its area.
        window->cursor = cursor;
        window->anchor = cursor;
    }
    window->surround = (bk_vim_surround){.has_text = true}; // Nothing, as if it went away.
    window->held.is_held = false; // The operator would take another text away.
    if (window->insert.one_command_start != BK_VIM_NOWHERE) {
        const uint32_t row = bk_vim_place_of(window, cursor).row;
        bk_vim_insert_command_goes(window, bk_vim_line_start(window, row));
    }
    bk_vim_replaced_forget(&window->insert);
    follow_forget(window);
    BK_ASSERT(window->insert.replaced_count == 0);
}

/// A change of the app, for the lines of a `:g`.
typedef struct follow_lines {
    uint64_t start;
    uint64_t end;
    int64_t more;       // How many bytes there are more after it.
    bool starts_line;   // Where it starts, a line does.
    bool has_break;     // It left whole lines, so what comes after it starts a line.
    bool has_less_rows; // The line where it starts goes away with it.
} follow_lines;

static follow_lines follow_lines_of(const bk_vim_window *window, uint32_t index) {
    const blk_document *document = window->buffer->document;
    blk_change change = {0};
    (void)blk_document_changes_from(document, index, &change, 1);
    BK_ASSERT(change.start.byte <= change.end_old.byte);
    BK_ASSERT(change.start.byte <= change.end_new.byte);
    const uint32_t start = follow_place(document, index + 1U, (uint32_t)change.start.byte, false);
    const uint32_t end = follow_place(document, index + 1U, (uint32_t)change.end_new.byte, false);
    const uint64_t rows_old = change.end_old.line - change.start.line;
    const uint64_t rows_new = change.end_new.line - change.start.line;
    return (follow_lines){.start = change.start.byte,
        .end = change.end_old.byte,
        .more = (int64_t)change.end_new.byte - (int64_t)change.end_old.byte,
        .starts_line = bk_vim_place_of(window, start).column == 0,
        .has_break = end > start && bk_vim_place_of(window, end).column == 0,
        .has_less_rows = rows_old > rows_new};
}

/// Where a line is after a change, or BK_VIM_NOWHERE if it went away, or into the one before.
static uint32_t follow_line(const follow_lines *change, uint32_t line) {
    BK_ASSERT(change->start <= change->end);
    BK_ASSERT(line < BK_VIM_NOWHERE);
    if (line < change->start) return line;
    if (line > change->end) return (uint32_t)((int64_t)line + change->more);
    if (line == change->start) {
        if (change->end > change->start) return change->has_less_rows ? BK_VIM_NOWHERE : line;
        return change->has_break ? (uint32_t)((int64_t)line + change->more) : line;
    }
    if (line < change->end) return BK_VIM_NOWHERE;
    if (!change->has_break && !change->starts_line) return BK_VIM_NOWHERE;
    return (uint32_t)((int64_t)line + change->more);
}

/// The lines that a `:g` or a `:normal` still has to go to, after the app changed the text while it
/// waited for an answer.
static void follow_frame(const bk_vim_window *window, bk_vim_frame *frame) {
    BK_SEEN(VIM_LINES_FOLLOW);
    const uint32_t count = blk_document_changes(window->buffer->document, NULL, 0);
    BK_ASSERT(frame->lines != NULL);
    BK_ASSERT(frame->line_at <= frame->lines_count);
    for (uint32_t index = 0; index < count && frame->line_at < frame->lines_count; index += 1) {
        const follow_lines change = follow_lines_of(window, index);
        const int64_t next = (int64_t)frame->lines[frame->line_at] + frame->moved;
        if ((int64_t)change.end < next) { // The most usual: it is one sum for all.
            frame->moved += change.more;
            continue;
        }
        uint32_t kept = frame->line_at;
        for (uint32_t line = frame->line_at; line < frame->lines_count; line += 1) {
            const uint32_t place = (uint32_t)((int64_t)frame->lines[line] + frame->moved);
            const uint32_t moved = follow_line(&change, place);
            if (moved == BK_VIM_NOWHERE) continue;
            frame->lines[kept] = moved;
            kept += 1;
        }
        frame->lines_count = kept;
        frame->moved = 0;
    }
}

/// The commands that go line by line, which wait for something meanwhile.
static void follow_frames(const bk_vim_window *window, bool knows_all) {
    struct blk_vim *vim = window->vim;
    BK_ASSERT(vim->frames_count <= BK_VIM_FRAMES_MAX);
    for (uint32_t index = 0; index < vim->frames_count; index += 1) {
        bk_vim_frame *frame = &vim->frames[index];
        BK_ASSERT(frame->window > 0);
        if (frame->window != window->id || frame->lines == NULL) continue;
        if (knows_all) {
            follow_frame(window, frame);
        } else {
            frame->is_lost = true;
        }
    }
}

/// Whether the selection is the one that the window shows, which went with the text to some side.
/// Each end may go to another one: it is before what is written there, or after it.
static bool follow_is_shown(const bk_vim_window *window, const bk_vim_sides *sides,
    const blk_selection *main, uint32_t count) {
    BK_ASSERT(count > 0);
    BK_ASSERT(sides->anchor[0] <= sides->anchor[1]);
    // Where a text went in, both ends of a cursor are the same one. If not, the app selected it.
    const bool was_empty = window->selected_anchor == window->selected_cursor;
    if (was_empty && main->anchor != main->cursor) return false;
    const bool has_anchor = main->anchor == sides->anchor[0] || main->anchor == sides->anchor[1];
    const bool has_cursor = main->cursor == sides->cursor[0] || main->cursor == sides->cursor[1];
    return count == window->selected_count && has_anchor && has_cursor;
}

void bk_vim_follow_editor(bk_vim_window *window, const bk_vim_sides *sides) {
    blk_selection main = {0};
    const uint32_t count = blk_editor_selections(window->editor, &main, 1);
    const bool is_shown = follow_is_shown(window, sides, &main, count);
    BK_ASSERT(count > 0);
    window->selected_anchor = is_shown ? (uint32_t)main.anchor : sides->anchor[0];
    window->selected_cursor = is_shown ? (uint32_t)main.cursor : sides->cursor[0];
    if (!is_shown || !sides->is_cursor || bk_vim_is_visual(window->mode)) return;
    window->cursor = (uint32_t)main.cursor;
    BK_ASSERT(window->cursor <= bk_vim_size(window));
}

/// The two sides of the selection after the last changes of the document.
static bk_vim_sides follow_sides(const bk_vim_window *window) {
    const blk_document *document = window->buffer->document;
    const uint32_t anchor = window->selected_anchor;
    const uint32_t cursor = window->selected_cursor;
    BK_ASSERT(window->selected_count > 0);
    BK_ASSERT(document != NULL);
    return (bk_vim_sides){.anchor = {follow_place(document, 0, anchor, false),
                              follow_place(document, 0, anchor, true)},
        .cursor = {follow_place(document, 0, cursor, false),
            follow_place(document, 0, cursor, true)},
        .is_cursor = window->cursor == cursor};
}

void bk_vim_follow_others(bk_vim_window *window, uint64_t before) {
    struct blk_vim *vim = window->vim;
    BK_ASSERT(window->buffer != NULL);
    BK_ASSERT(vim->frames_count <= BK_VIM_FRAMES_MAX);
    for (uint32_t index = 0; index < vim->windows_max; index += 1) {
        bk_vim_window *other = &vim->windows[index];
        if (other == window || other->buffer != window->buffer) continue;
        if (other->version != before) continue; // Its next key sees that the text is another one.
        const bk_vim_sides sides = follow_sides(other);
        follow_text(other, false);
        bk_vim_follow_editor(other, &sides);
        other->version = window->version;
        other->change_has_others = true;
    }
    for (uint32_t index = 0; index < vim->frames_count; index += 1) {
        bk_vim_frame *frame = &vim->frames[index];
        if (vim->windows[frame->window - 1U].buffer != window->buffer) continue;
        if (frame->lines == NULL) continue;
        for (uint32_t line = frame->line_at; line < frame->lines_count; line += 1) {
            const int64_t place = (int64_t)frame->lines[line] + frame->moved;
            frame->lines[line] = follow_place(window->buffer->document, 0, (uint32_t)place, false);
        }
        frame->moved = 0;
    }
}

/// The place before the letter that ends in one, or the end of the line before.
static uint32_t follow_before(const bk_vim_window *window, uint32_t place) {
    const bk_vim_place at = bk_vim_place_of(window, place);
    BK_ASSERT(at.column <= place);
    BK_ASSERT(place <= bk_vim_size(window));
    if (place == 0) return 0;
    if (at.column == 0) return place - 1U;
    return place - at.column + bk_vim_letter_before(window, at);
}

/// The cursor and the other end are on letters of the text.
static void follow_clamp(bk_vim_window *window) {
    const uint32_t size = bk_vim_size(window);
    if (window->cursor > size) window->cursor = size;
    if (window->anchor > size) window->anchor = size;
    const bk_vim_place cursor = bk_vim_place_of(window, window->cursor);
    if (window->mode == BK_VIM_NORMAL) window->cursor = bk_vim_byte_on_letter(window, cursor);
    if (bk_vim_is_visual(window->mode)) {
        const bk_vim_place anchor = bk_vim_place_of(window, window->anchor);
        window->cursor = bk_vim_byte_of(window, bk_vim_in_line(window, cursor));
        window->anchor = bk_vim_byte_of(window, bk_vim_in_line(window, anchor));
    }
    BK_ASSERT(window->cursor <= size);
    BK_ASSERT(window->anchor <= size);
}

/// The app selected something: a click, or another command of its editor.
static void follow_selection(
    bk_vim_window *window, const blk_selection *main, uint32_t count, bk_vim_told told) {
    uint32_t anchor = (uint32_t)main->anchor;
    uint32_t cursor = (uint32_t)main->cursor;
    BK_ASSERT(cursor <= bk_vim_size(window));
    BK_ASSERT(count > 0);
    if (told.is_jump) bk_vim_jump_add(window, window->cursor);
    const bool inserts = window->mode == BK_VIM_INSERT || window->mode == BK_VIM_REPLACE;
    // The places of a snippet that somebody else closed are only cursors.
    bool is_empty = anchor == cursor && (count == 1 || inserts);
    // As after a cursor key, what was typed is not written again for the count.
    if (inserts) window->insert.count = 1;
    // An edit of somebody else may close a snippet and leave its place selected: nobody chose it.
    const bool was_place = told.has_edits && window->shows_places;
    const bool stays = is_empty || was_place || !told.is_told || bk_vim_places_are_open(window);
    if (window->mode == BK_VIM_COMMAND_LINE || (inserts && stays)) {
        // After an edit it is the app that wrote something, as the other bracket.
        const bool is_click = inserts && !told.has_edits && window->cursor != cursor;
        if (is_click) bk_vim_insert_click(window, cursor);
        // The next letter takes the place of what is selected. In the next place of a snippet, all
        // that is before is of the snippet.
        if (is_click) follow_apart(window, anchor, cursor);
        if (is_click && bk_vim_places_are_open(window)) window->insert.apart = UINT32_MAX;
        bk_vim_run_forget_repeat(window, true);
        window->cursor = cursor;
        if (inserts) bk_vim_insert_alone(window);
        window->wants_again = true;
        return;
    }
    if (inserts) {
        // The mouse goes on after a click, and the text where it started stays.
        window->insert.left_row = BK_VIM_NOWHERE;
        bk_vim_run_forget_repeat(window, false);
        // It may take away the blanks that it wrote, and the editor moves its selection then.
        bk_vim_insert_leave(window);
        blk_selection moved = {0};
        const uint32_t moved_count = blk_editor_selections(window->editor, &moved, 1);
        BK_ASSERT(moved_count > 0);
        anchor = (uint32_t)moved.anchor;
        cursor = (uint32_t)moved.cursor;
        is_empty = anchor == cursor && moved_count == 1;
    }
    if (is_empty) {
        // A letter that a command of the area waited for is not of the ones without it.
        if (told.is_told || bk_vim_is_visual(window->mode)) bk_vim_pending_clear(window);
        if (bk_vim_is_visual(window->mode)) bk_vim_visual_close(window);
        window->cursor = bk_vim_byte_on_letter(window, bk_vim_place_of(window, cursor));
        window->wants_again = true;
        return;
    }
    bk_vim_pending_clear(window);
    bk_vim_area_lose(window);
    window->mode = BK_VIM_VISUAL;
    window->block_columns = 0;
    window->anchor = anchor <= cursor ? anchor : follow_before(window, anchor);
    window->cursor = anchor < cursor ? follow_before(window, cursor) : cursor;
    window->typed_cursor = window->anchor; // As where `v` was typed.
    window->has_typed_cursor = true;
    window->wants_again = true;
}

/// Somebody else wrote in the middle of a step of undo that is open here, as an insert between two
/// keys, or a `:g` that waits. What comes now is another step, or it would go with the one of the
/// app, or of another window. If the last step is still the one of here, it goes on: the app wrote
/// in it, or it was another person, whose edits are not undone in this document.
static void follow_step(bk_vim_window *window) {
    uint32_t tag = 0;
    BK_ASSERT(window->buffer != NULL);
    if (!window->change_has_others) return;
    window->change_has_others = false;
    if (window->change_depth == 0 || !window->change_has_edits) return;
    const blk_result found = blk_document_undo_tag(window->buffer->document, 0, &tag);
    if (found == BLK_OK && tag == window->change_tag) return;
    BK_SEEN(VIM_STEP_IS_CUT);
    bk_vim_change_again(window);
    BK_ASSERT(!window->change_has_edits);
}

void bk_vim_follow(bk_vim_window *window, bk_vim_told told) {
    const blk_document *document = window->buffer->document;
    const uint64_t version = bk_vim_version(window);
    blk_selection main = {0};
    const uint32_t count = blk_editor_selections(window->editor, &main, 1);
    BK_ASSERT(count > 0);
    bool is_same = count == window->selected_count && main.anchor == window->selected_anchor &&
                   main.cursor == window->selected_cursor;
    told.has_edits = window->version != version;
    follow_last_line(window);
    if (told.has_edits) {
        const bool knows_all = blk_document_changes_since(document) == window->version;
        if (knows_all) {
            const bk_vim_sides sides = follow_sides(window);
            is_same = follow_is_shown(window, &sides, &main, count);
            const bool inserts = window->mode == BK_VIM_INSERT || window->mode == BK_VIM_REPLACE;
            if (inserts && bk_vim_repeat_is_of(window)) {
                follow_record(window, (uint32_t)main.cursor);
            }
            follow_text(window, true);
            // The editor knows on which side of a text that is written there it is.
            if (inserts && sides.is_cursor) window->cursor = (uint32_t)main.cursor;
        } else {
            is_same = false; // Also with the same numbers, it is another place.
            follow_lost(window, (uint32_t)main.cursor);
        }
        follow_frames(window, knows_all);
        window->version = version;
        bk_vim_undo_second_after(window); // Of the app: since the last key, so it is of now.
    }
    follow_clamp(window);
    if (told.has_edits && !window->wrote_places) window->change_has_others = true;
    follow_step(window);
    if (told.has_edits) bk_vim_insert_indent_goes(window);
    if (!is_same) {
        follow_selection(window, &main, count, told);
        // The end of an insert may have made the text shorter.
        follow_clamp(window);
        if (told.is_jump) bk_vim_jump_ends(window);
    }
    // The places of a snippet are of the editor, and a key that is not for them says so.
    window->keeps_selections = bk_vim_places_are_open(window);
    // Escape closed the one of the insert, so this one is of the app: its places are not for a
    // count.
    if (window->keeps_selections) bk_vim_run_forget_repeat(window, true);
    BK_ASSERT(window->cursor <= bk_vim_size(window));
    BK_ASSERT(window->anchor <= bk_vim_size(window));
}

/// The place after the letter of a place. At the end of a line, it is its line break.
static uint32_t follow_after(const bk_vim_window *window, uint32_t place) {
    const bk_vim_place at = bk_vim_place_of(window, place);
    const uint32_t size = bk_vim_line_size(window, at.row);
    BK_ASSERT(at.column <= size);
    BK_ASSERT(at.column <= place);
    if (at.column >= size) return bk_vim_line_next(window, at.row);
    return place - at.column + bk_vim_letter_after(window, at);
}

/// The rows of a block, with the one of the cursor first. False if there are too many.
static bool follow_show_block(bk_vim_window *window) {
    const bk_vim_region region = bk_vim_visual_region(window);
    BK_ASSERT(region.kind == BK_VIM_BLOCK);
    const uint32_t rows = region.end.row - region.start.row + 1U;
    if (rows > ROWS_SHOWN_MAX) return false;
    blk_selection *all = bk_vim_scratch_take(
        &window->vim->scratch, (uint64_t)rows * sizeof(blk_selection));
    if (all == NULL) return false;
    const uint32_t cursor_row = bk_vim_place_of(window, window->cursor).row;
    const bool is_left = bk_vim_visual_is_left(window);
    uint32_t next = 1;
    for (uint32_t row = region.start.row; row <= region.end.row; row += 1) {
        const bk_vim_letters letters = bk_vim_block_letters(window, row, region.left, region.right);
        const uint64_t start = (uint64_t)bk_vim_line_start(window, row) + letters.start;
        const uint64_t end = (uint64_t)bk_vim_line_start(window, row) + letters.end;
        const uint32_t at = row == cursor_row ? 0U : next;
        if (row != cursor_row) next += 1;
        BK_ASSERT(at < rows);
        all[at] = (blk_selection){.anchor = is_left ? end : start, .cursor = is_left ? start : end};
    }
    return blk_editor_select(window->editor, all, rows, NULL) == BLK_OK;
}

static blk_selection follow_wanted(const bk_vim_window *window) {
    const uint32_t cursor = window->cursor;
    const uint32_t anchor = window->anchor;
    BK_ASSERT(cursor <= bk_vim_size(window));
    if (window->mode == BK_VIM_VISUAL_LINE) {
        const uint32_t cursor_row = bk_vim_place_of(window, cursor).row;
        const uint32_t anchor_row = bk_vim_place_of(window, anchor).row;
        const bool is_down = cursor_row >= anchor_row;
        const uint32_t start = bk_vim_line_start(window, is_down ? anchor_row : cursor_row);
        const uint32_t end = bk_vim_line_next(window, is_down ? cursor_row : anchor_row);
        return (blk_selection){.anchor = is_down ? start : end, .cursor = is_down ? end : start};
    }
    if (window->mode == BK_VIM_VISUAL || window->mode == BK_VIM_VISUAL_BLOCK) {
        BK_ASSERT(anchor <= bk_vim_size(window));
        if (anchor <= cursor) {
            return (blk_selection){.anchor = anchor, .cursor = follow_after(window, cursor)};
        }
        return (blk_selection){.anchor = follow_after(window, anchor), .cursor = cursor};
    }
    return (blk_selection){.anchor = cursor, .cursor = cursor};
}

void bk_vim_follow_places(bk_vim_window *window) {
    if (!window->wrote_places) return;
    BK_ASSERT(window->editor != NULL);
    // The insert goes on also if it closed the snippet, and then with one cursor.
    bk_vim_follow(window, (bk_vim_told){0});
    window->wrote_places = false;
    // The next key may come in this same call, and go back to the selection of before.
    blk_selection now = {0};
    window->selected_count = blk_editor_selections(window->editor, &now, 1);
    window->selected_anchor = (uint32_t)now.anchor;
    window->selected_cursor = (uint32_t)now.cursor;
    BK_ASSERT(window->selected_count > 0);
}

void bk_vim_follow_leave(bk_vim_window *window) {
    BK_ASSERT(window->buffer != NULL);
    BK_ASSERT(!window->has_sides || window->view != NULL);
    if (!window->has_sides) return;
    window->has_sides = false;
    for (uint32_t side = 0; side < 2U; side += 1) {
        const blk_result removed = blk_anchor_remove(
            window->buffer->document, window->selected_sides[side]);
        BK_ASSERT(removed == BLK_OK);
    }
}

/// The two places where the edits took the cursor that was shown, as `bk_vim_sides` has them.
static void follow_sides_now(const bk_vim_window *window, uint64_t places[2]) {
    BK_ASSERT(window->has_sides);
    for (uint32_t side = 0; side < 2U; side += 1) {
        const blk_result found = blk_anchor_place(
            window->buffer->document, window->selected_sides[side], &places[side]);
        BK_ASSERT(found == BLK_OK);
    }
    BK_ASSERT(places[0] <= places[1]);
}

/// The document only knows its last change, and an app may do many before it says it.
static void follow_sides_keep(bk_vim_window *window) {
    static const uint32_t sides[2] = {BLK_SIDE_BEFORE, BLK_SIDE_AFTER};
    blk_document *document = window->buffer->document;
    const uint32_t cursor = window->selected_cursor;
    BK_ASSERT(cursor <= bk_vim_size(window));
    if (window->view == NULL) return;
    if (window->has_sides) {
        uint64_t places[2] = {0};
        follow_sides_now(window, places);
        if (places[0] == cursor && places[1] == cursor) return;
    }
    bk_vim_follow_leave(window);
    blk_anchor *all = window->selected_sides;
    if (blk_anchor_add(document, cursor, sides[0], &all[0]) != BLK_OK) return;
    window->has_sides = blk_anchor_add(document, cursor, sides[1], &all[1]) == BLK_OK;
    if (window->has_sides) return;
    const blk_result removed = blk_anchor_remove(document, all[0]);
    BK_ASSERT(removed == BLK_OK);
}

bool bk_vim_follow_is_still(const bk_vim_window *window) {
    blk_selection main = {0};
    const uint32_t count = blk_editor_selections(window->editor, &main, 1);
    BK_ASSERT(count > 0);
    BK_ASSERT(window->buffer != NULL);
    if (!window->has_sides) {
        return window->version == bk_vim_version(window) && main.cursor == window->selected_cursor;
    }
    uint64_t places[2] = {0};
    follow_sides_now(window, places);
    return main.cursor >= places[0] && main.cursor <= places[1];
}

void bk_vim_show(bk_vim_window *window) {
    BK_ASSERT(window->editor != NULL);
    BK_ASSERT(window->cursor <= bk_vim_size(window));
    // Or the editor would go back to where the cursor was before what it wrote in a place.
    BK_ASSERT(!window->wrote_places);
    blk_selection now = {0};
    (void)blk_editor_selections(window->editor, &now, 1);
    const bool inserts = window->mode == BK_VIM_INSERT || window->mode == BK_VIM_REPLACE;
    const bool is_kept = window->keeps_selections && inserts && now.cursor == window->cursor;
    window->keeps_selections = false;
    window->shows_places = is_kept;
    if (!is_kept && (window->mode != BK_VIM_VISUAL_BLOCK || !follow_show_block(window))) {
        const blk_selection wanted = follow_wanted(window);
        const uint32_t count = blk_editor_selections(window->editor, &now, 1);
        if (count != 1 || now.anchor != wanted.anchor || now.cursor != wanted.cursor) {
            // While the app types with an input method it stays, and the next key puts it.
            (void)blk_editor_select(window->editor, &wanted, 1, NULL);
        }
    }
    window->selected_count = blk_editor_selections(window->editor, &now, 1);
    window->selected_anchor = (uint32_t)now.anchor;
    window->selected_cursor = (uint32_t)now.cursor;
    window->version = bk_vim_version(window);
    follow_sides_keep(window);
}

uint32_t bk_vim_state_flags(const bk_vim_window *window) {
    const struct blk_vim *vim = window->vim;
    BK_ASSERT(vim != NULL);
    BK_ASSERT(window->pending.op <= BK_VIM_OP_ACTION);
    uint32_t flags = 0;
    if (window->pending.op != BK_VIM_OP_NONE) flags |= BLK_VIM_STATE_OPERATOR;
    if (vim->blocked.number != 0) flags |= BLK_VIM_STATE_WAITING;
    if (vim->options.highlights && vim->search.is_shown) flags |= BLK_VIM_STATE_MATCHES;
    // While that command inserts something, as a `.` does, it is an insert as any other.
    const bool inserts = window->mode == BK_VIM_INSERT || window->mode == BK_VIM_REPLACE;
    if (window->insert.one_command != 0 && !inserts) flags |= BLK_VIM_STATE_ONE_COMMAND;
    if (window->is_finding) flags |= BLK_VIM_STATE_FINDING;
    if (window->buffer->is_almost_full) flags |= BLK_VIM_STATE_ALMOST_FULL;
    return flags;
}

static uint64_t follow_hash(uint64_t hash, bk_vim_text text) {
    uint64_t next = hash;
    BK_ASSERT(text.bytes != NULL || text.size == 0);
    for (uint32_t at = 0; at < text.size; at += 1) next = (next ^ text.bytes[at]) * HASH_STEP;
    BK_ASSERT(text.size > 0 || next == hash);
    return (next ^ text.size) * HASH_STEP;
}

/// The keys of a command that is not complete, as text.
static void follow_keys(bk_vim_window *window) {
    const struct blk_vim *vim = window->vim;
    BK_ASSERT(window->pending.keys_count <= BK_VIM_PENDING_KEYS);
    BK_ASSERT(window->shown.room > 0);
    bk_vim_build build = bk_vim_build_open(&window->vim->scratch);
    for (uint32_t index = 0; index < window->pending.keys_count; index += 1) {
        bk_vim_notation_write(vim, &build, window->pending.keys[index]);
    }
    if (vim->waits_mapping && vim->keys_window == window->id) {
        for (uint32_t index = vim->typeahead.count; index > 0; index -= 1) {
            if (vim->typeahead.keys[index - 1U].is_turns) break;
            bk_vim_notation_write(vim, &build, vim->typeahead.keys[index - 1U].key);
        }
    }
    window->shown.size = 0;
    (void)bk_vim_kept_set(&window->shown, bk_vim_build_text(&build));
}

void bk_vim_tell(bk_vim_window *window) {
    struct blk_vim *vim = window->vim;
    follow_keys(window);
    bk_vim_event event = {.kind = BLK_VIM_EVENT_MODE, .window = window->id, .count = 1};
    if (window->mode != window->mode_told) {
        window->mode_told = window->mode;
        (void)bk_vim_event_add(vim, &event, (bk_vim_text){0}, (bk_vim_text){0});
    }
    const uint32_t numbers[] = {
        window->line.cursor, vim->recording, bk_vim_state_flags(window), window->line.is_confirm};
    uint64_t hash = follow_hash(HASH_START, bk_vim_kept_text(&window->shown));
    if (window->mode == BK_VIM_COMMAND_LINE) {
        hash = follow_hash(hash, bk_vim_kept_text(&window->line.text));
    }
    for (uint32_t index = 0; index < sizeof(numbers) / sizeof(numbers[0]); index += 1) {
        hash = (hash ^ numbers[index]) * HASH_STEP;
    }
    if (hash == window->status) return;
    window->status = hash;
    event.kind = BLK_VIM_EVENT_STATE;
    (void)bk_vim_event_add(vim, &event, (bk_vim_text){0}, (bk_vim_text){0});
    BK_ASSERT(window->status == hash);
    BK_ASSERT(window->mode_told == window->mode);
}

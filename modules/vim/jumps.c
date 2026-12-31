#define BLK_UNSTABLE
#include "vim/jumps.h"

#include "base/assert.h"
#include "base/memory.h"

#include "vim/changes.h"
#include "vim/edits.h"
#include "vim/ex_parts.h"
#include "vim/far_marks.h"
#include "vim/letters.h"
#include "vim/lines.h"
#include "vim/motions.h"
#include "vim/scratch.h"
#include "vim/structs.h"
#include "vim/visual.h"

#include <stdbool.h>
#include <stddef.h>
#include <stdint.h>

static void jumps_drop(bk_vim_window *window, uint32_t index) {
    BK_ASSERT(index < window->jumps_count);
    BK_ASSERT(window->jumps_count <= BK_VIM_JUMPS_MAX);
    bk_vim_mark_clear(window, &window->jumps[index]);
    const uint32_t after = window->jumps_count - index - 1U;
    bk_memory_move(
        &window->jumps[index], &window->jumps[index + 1U], (uint64_t)after * sizeof(bk_vim_mark));
    window->jumps_count -= 1;
}

static bk_vim_mark_before jumps_mark_keep(const bk_vim_window *window, const bk_vim_mark *mark) {
    const uint32_t place = bk_vim_mark_place(window, mark);
    BK_ASSERT(place == BK_VIM_NOWHERE || place <= bk_vim_size(window));
    return (bk_vim_mark_before){.place = place, .over = mark->is_set ? mark->over : 0U};
}

static void jumps_mark_restore(
    const bk_vim_window *window, bk_vim_mark *mark, bk_vim_mark_before before) {
    if (before.place == BK_VIM_NOWHERE) return;
    bk_vim_mark_set(window, mark, before.place);
    // Without it, the mark would not go back to its column when the line grows again (#805).
    if (mark->is_set) mark->over = before.over;
    BK_ASSERT(!mark->is_set || bk_vim_mark_place(window, mark) == before.place);
}

/// Before the first jump of a unit that may have to start again.
static void jumps_keep(const bk_vim_window *window) {
    bk_vim_room *room = &window->vim->room;
    bk_vim_jumps_before *before = &room->jumps;
    if (!room->is_open || room->has_edits || before->is_kept) return;
    BK_ASSERT(room->window.id == window->id);
    BK_ASSERT(window->jumps_count <= BK_VIM_JUMPS_MAX);
    for (uint32_t index = 0; index < window->jumps_count; index += 1) {
        before->places[index] = jumps_mark_keep(window, &window->jumps[index]);
    }
    before->count = window->jumps_count;
    before->at = window->jump_at;
    before->mark = jumps_mark_keep(window, &window->jump_mark);
    before->mark_before = jumps_mark_keep(window, &window->jump_mark_before);
    before->is_kept = true;
}

void bk_vim_jumps_restore(bk_vim_window *window) {
    const bk_vim_jumps_before *before = &window->vim->room.jumps;
    BK_ASSERT(before->is_kept);
    BK_ASSERT(before->count <= BK_VIM_JUMPS_MAX);
    bk_vim_jumps_clear(window);
    for (uint32_t index = 0; index < before->count; index += 1) {
        bk_vim_mark *jump = &window->jumps[window->jumps_count];
        *jump = (bk_vim_mark){0};
        jumps_mark_restore(window, jump, before->places[index]);
        if (jump->is_set) window->jumps_count += 1;
    }
    jumps_mark_restore(window, &window->jump_mark, before->mark);
    jumps_mark_restore(window, &window->jump_mark_before, before->mark_before);
    window->jump_at = before->at < window->jumps_count ? before->at : window->jumps_count;
}

static uint32_t jumps_row(const bk_vim_window *window, uint32_t index) {
    BK_ASSERT(index < window->jumps_count);
    return bk_vim_place_of(window, bk_vim_mark_place(window, &window->jumps[index])).row;
}

/// After the last one, and the older one of its line stays. It is where `''` goes too.
static void jumps_put(bk_vim_window *window, uint32_t place) {
    BK_ASSERT(window->jumps_count <= BK_VIM_JUMPS_MAX);
    jumps_keep(window);
    if (window->jumps_count == BK_VIM_JUMPS_MAX) jumps_drop(window, 0);
    bk_vim_mark *added = &window->jumps[window->jumps_count];
    *added = (bk_vim_mark){0};
    bk_vim_mark_set(window, added, place);
    if (added->is_set) window->jumps_count += 1;
    window->jump_at = window->jumps_count;
    bk_vim_mark_clear(window, &window->jump_mark_before);
    window->jump_mark_before = window->jump_mark;
    window->jump_mark = (bk_vim_mark){0};
    bk_vim_mark_set(window, &window->jump_mark, place);
    if (!window->jump_mark.is_set) { // The document has no room for both.
        bk_vim_mark_clear(window, &window->jump_mark_before);
        bk_vim_mark_set(window, &window->jump_mark, place);
    }
    BK_ASSERT(window->jumps_count <= BK_VIM_JUMPS_MAX);
}

static void jumps_add(bk_vim_window *window, uint32_t place) {
    const uint32_t row = bk_vim_place_of(window, place).row;
    BK_ASSERT(window->jumps_count <= BK_VIM_JUMPS_MAX);
    jumps_keep(window);
    // One for each line: the older one goes away.
    uint32_t index = 0;
    while (index < window->jumps_count) {
        if (jumps_row(window, index) == row) {
            jumps_drop(window, index);
        } else {
            index += 1;
        }
    }
    jumps_put(window, place);
}

void bk_vim_jump_add(bk_vim_window *window, uint32_t place) {
    BK_ASSERT(place <= bk_vim_size(window));
    BK_ASSERT(window->buffer != NULL);
    // A `:g` adds the place where it starts, and nothing of what it does adds another one.
    if (!bk_vim_ex_in_global(window)) jumps_add(window, place);
}

void bk_vim_jump_set(bk_vim_window *window, uint32_t place) {
    BK_ASSERT(place <= bk_vim_size(window));
    BK_ASSERT(window->buffer != NULL);
    if (bk_vim_ex_in_global(window)) return;
    jumps_add(window, place);
    bk_vim_mark_clear(window, &window->jump_mark_before);
}

void bk_vim_jump_ends(bk_vim_window *window) {
    bk_vim_mark *mark = &window->jump_mark;
    bk_vim_mark *before = &window->jump_mark_before;
    BK_ASSERT(window->buffer != NULL);
    if (!before->is_set) return;
    // A column that is not in the line any more is another place.
    const bool is_still = mark->over == 0 && bk_vim_mark_place(window, mark) == window->cursor;
    if (mark->is_set && !is_still) {
        bk_vim_mark_clear(window, before);
        return;
    }
    bk_vim_mark_clear(window, mark);
    *mark = *before;
    *before = (bk_vim_mark){0};
    BK_ASSERT(mark->is_set);
}

/// One for each line, and the last one stays: lines that went away may have left two in one.
static void jumps_one_a_line(bk_vim_window *window) {
    uint32_t rows[BK_VIM_JUMPS_MAX]; // Of the ones that stay.
    uint32_t count = 0;
    BK_ASSERT(window->jumps_count <= BK_VIM_JUMPS_MAX);
    for (uint32_t index = window->jumps_count; index > 0; index -= 1) {
        const uint32_t row = jumps_row(window, index - 1U);
        uint32_t same = 0;
        while (same < count && rows[same] != row) same += 1;
        if (same == count) {
            rows[count] = row;
            count += 1;
        } else {
            jumps_drop(window, index - 1U);
            if (index <= window->jump_at) window->jump_at -= 1;
        }
    }
    BK_ASSERT(window->jump_at <= window->jumps_count);
}

bool bk_vim_jump_go(bk_vim_window *window, uint32_t count, bool is_back) {
    BK_ASSERT(count > 0);
    BK_ASSERT(window->jump_at <= window->jumps_count);
    jumps_keep(window);
    jumps_one_a_line(window);
    // At the end of the list, the last one is no place to go to if the cursor is in its line. It
    // goes away, also if there is no other.
    const uint32_t row = bk_vim_place_of(window, window->cursor).row;
    const uint32_t last = window->jumps_count;
    if (last > 0 && window->jump_at == last && jumps_row(window, last - 1U) == row) {
        jumps_drop(window, last - 1U);
        window->jump_at = window->jumps_count;
    }
    if (is_back) {
        if (count > window->jump_at) return false;
        // The place where it goes back from can be reached with CTRL-I.
        if (window->jump_at == window->jumps_count) {
            // The one of this line that was there counts until the next command.
            jumps_put(window, window->cursor);
            if (window->jumps_count == 0) return false;
            window->jump_at = window->jumps_count - 1U;
        }
        if (count > window->jump_at) return false;
        window->jump_at -= count;
    } else {
        if (count >= window->jumps_count - window->jump_at) return false;
        window->jump_at += count;
    }
    const uint32_t place = bk_vim_mark_place(window, &window->jumps[window->jump_at]);
    window->cursor = bk_vim_byte_on_letter(window, bk_vim_place_of(window, place));
    window->wants_again = true;
    return true;
}

void bk_vim_jumps_clear(bk_vim_window *window) {
    BK_ASSERT(window->buffer != NULL);
    while (window->jumps_count > 0) jumps_drop(window, window->jumps_count - 1U);
    bk_vim_mark_clear(window, &window->jump_mark);
    bk_vim_mark_clear(window, &window->jump_mark_before);
    window->jump_at = 0;
    BK_ASSERT(!window->jump_mark.is_set);
}

static bk_vim_special jumps_special(uint32_t letter) {
    BK_ASSERT(letter != 0);
    BK_ASSERT(BK_VIM_MARK_SPECIALS > BK_VIM_MARK_QUOTE);
    switch (letter) {
    case '[':
        return BK_VIM_MARK_START;
    case ']':
        return BK_VIM_MARK_END;
    case '.':
        return BK_VIM_MARK_CHANGE;
    case '^':
        return BK_VIM_MARK_INSERT;
    case '"':
        return BK_VIM_MARK_QUOTE;
    default:
        return BK_VIM_MARK_SPECIALS;
    }
}

/// `'<` and `'>`. If the area was of lines they are the start of a line and the end of one.
static uint32_t jumps_area(const bk_vim_window *window, bool is_end) {
    bk_vim_visual visual = {.mode = BK_VIM_NORMAL};
    BK_ASSERT(window->buffer != NULL);
    if (!bk_vim_visual_last(window, &visual)) return BK_VIM_NOWHERE;
    const uint32_t first = visual.start < visual.end ? visual.start : visual.end;
    const uint32_t last = visual.start < visual.end ? visual.end : visual.start;
    BK_ASSERT(first <= last);
    if (visual.mode != BK_VIM_VISUAL_LINE) return is_end ? last : first;
    if (!is_end) return bk_vim_line_start(window, bk_vim_place_of(window, first).row);
    return bk_vim_line_end(window, bk_vim_place_of(window, last).row);
}

/// The place of a letter in the marks of a document.
static uint32_t jumps_index(uint32_t letter) {
    BK_ASSERT(bk_vim_is_alpha(letter));
    const uint32_t index = bk_vim_far_is(letter) ? BK_VIM_MARKS_SMALL + (letter - 'A')
                                                 : letter - 'a';
    BK_ASSERT(index < BK_VIM_MARKS);
    return index;
}

/// The marks that are always there, and that nobody sets: where the paragraph and the sentence of
/// the cursor start and end.
static bool jumps_is_around(uint32_t letter) {
    return letter == '{' || letter == '}' || letter == '(' || letter == ')';
}

/// Where the motion with the name of the mark goes. Only an area and a command after CTRL-O may
/// have the end of a line.
static uint32_t jumps_around(const bk_vim_window *window, uint32_t letter) {
    bk_vim_place place = bk_vim_place_of(window, window->cursor);
    BK_ASSERT(jumps_is_around(letter));
    const bool is_forward = letter == '}' || letter == ')';
    bool is_found = false;
    if (letter == '{' || letter == '}') {
        bk_vim_paragraph paragraph = {.count = 1, .is_forward = is_forward};
        is_found = bk_vim_find_paragraph(window, &place, &paragraph);
    } else {
        is_found = bk_vim_find_sentence(window, &place, is_forward, 1);
    }
    if (!is_found) return BK_VIM_NOWHERE;
    if (!bk_vim_is_visual(window->mode) && window->insert.one_command == 0) {
        const uint32_t last = bk_vim_last_column(window, place.row);
        if (place.column > last) place.column = last;
    }
    BK_ASSERT(place.row <= bk_vim_row_last(window));
    return bk_vim_byte_of(window, place);
}

uint32_t bk_vim_letter_mark(const bk_vim_window *window, uint32_t letter) {
    const bk_vim_buffer *buffer = window->buffer;
    BK_ASSERT(buffer != NULL);
    if (bk_vim_is_alpha(letter)) {
        return bk_vim_mark_place(window, &buffer->marks[jumps_index(letter)]);
    }
    if (letter == '\'' || letter == '`') return bk_vim_mark_place(window, &window->jump_mark);
    if (letter == '<' || letter == '>') return jumps_area(window, letter == '>');
    if (jumps_is_around(letter)) return jumps_around(window, letter);
    const bk_vim_special special = jumps_special(letter);
    if (special == BK_VIM_MARK_SPECIALS) return BK_VIM_NOWHERE;
    const uint32_t place = bk_vim_mark_place(window, &buffer->specials[special]);
    return place == BK_VIM_NOWHERE && letter == '"' ? 0 : place;
}

bool bk_vim_letter_mark_set(bk_vim_window *window, uint32_t letter, uint32_t place) {
    bk_vim_buffer *buffer = window->buffer;
    BK_ASSERT(place <= bk_vim_size(window));
    if (bk_vim_is_alpha(letter)) {
        const uint32_t index = jumps_index(letter);
        if (bk_vim_far_is(letter)) bk_vim_far_forget(window->vim, letter);
        bk_vim_mark_set(window, &buffer->marks[index], place);
        window->vim->stamp_last += 1U;
        buffer->mark_stamps[index] = window->vim->stamp_last;
        return true;
    }
    if (letter == '\'' || letter == '`') {
        bk_vim_jump_set(window, place);
        return true;
    }
    if (letter == '<' || letter == '>') {
        bk_vim_visual visual = {.mode = BK_VIM_NORMAL};
        if (!bk_vim_visual_last(window, &visual)) {
            visual = (bk_vim_visual){.mode = BK_VIM_VISUAL, .start = place, .end = place};
        }
        if (letter == '<') visual.start = place;
        if (letter == '>') visual.end = place;
        bk_vim_visual_keep(window, &visual);
        return true;
    }
    if (letter != '[' && letter != ']') return false;
    bk_vim_mark_set(window, &buffer->specials[jumps_special(letter)], place);
    return true;
}

/// Where a place is after some lines moved.
static uint32_t jumps_moved(const bk_vim_lines_moved *moved, uint32_t place) {
    const uint32_t end = moved->start + moved->bytes;
    const bool goes_up = moved->to <= moved->start;
    BK_ASSERT(moved->bytes > 0);
    BK_ASSERT(goes_up || moved->to >= end);
    if (place >= moved->start && place < end) {
        const uint32_t first = goes_up ? moved->to : moved->to - moved->bytes;
        return first + (place - moved->start);
    }
    // The lines between go the other way.
    if (goes_up && place >= moved->to && place < moved->start) return place + moved->bytes;
    if (!goes_up && place >= end && place < moved->to) return place - moved->bytes;
    return place;
}

/// What one window, and the document of all of them, have that goes with its line.
#define FOLLOWERS_OF_BUFFER (BK_VIM_MARKS + (uint32_t)BK_VIM_MARK_SPECIALS + BK_VIM_CHANGES_MAX)
#define FOLLOWERS_OF_WINDOW (BK_VIM_JUMPS_MAX + 4U)

static void jumps_follow(const bk_vim_window *window, const bk_vim_lines_moved *moved,
    bk_vim_followers *followers, bk_vim_mark *mark) {
    if (!mark->is_set) return;
    const uint32_t place = bk_vim_mark_place(window, mark);
    BK_ASSERT(followers->all != NULL);
    BK_ASSERT(place <= bk_vim_size(window));
    followers->all[followers->count] = (bk_vim_follower){
        .mark = mark, .place = jumps_moved(moved, place)};
    followers->count += 1;
}

bool bk_vim_followers_find(
    bk_vim_window *window, const bk_vim_lines_moved *moved, bk_vim_followers *followers) {
    struct blk_vim *vim = window->vim;
    bk_vim_buffer *buffer = window->buffer;
    const uint64_t most = FOLLOWERS_OF_BUFFER + ((uint64_t)buffer->windows * FOLLOWERS_OF_WINDOW);
    BK_ASSERT(buffer->windows > 0);
    *followers = (bk_vim_followers){
        .all = bk_vim_scratch_take(&vim->scratch, most * sizeof(bk_vim_follower))};
    if (vim->scratch.is_full) return false;
    for (uint32_t index = 0; index < BK_VIM_MARKS; index += 1) {
        jumps_follow(window, moved, followers, &buffer->marks[index]);
    }
    for (uint32_t index = 0; index < BK_VIM_MARK_SPECIALS; index += 1) {
        if (bk_vim_special_is_of_change(index)) continue;
        jumps_follow(window, moved, followers, &buffer->specials[index]);
    }
    for (uint32_t index = 0; index < buffer->changes_count; index += 1) {
        jumps_follow(window, moved, followers, &buffer->changes[index]);
    }
    for (uint32_t at = 0; at < vim->windows_max; at += 1) {
        bk_vim_window *other = &vim->windows[at];
        if (other->buffer != buffer) continue;
        for (uint32_t index = 0; index < other->jumps_count; index += 1) {
            jumps_follow(window, moved, followers, &other->jumps[index]);
        }
        jumps_follow(window, moved, followers, &other->jump_mark);
        jumps_follow(window, moved, followers, &other->jump_mark_before);
        if (other == window) continue;
        uint32_t *const cursors[] = {&other->cursor, &other->anchor};
        for (uint32_t index = 0; index < 2; index += 1) {
            followers->all[followers->count] = (bk_vim_follower){
                .cursor = cursors[index], .place = jumps_moved(moved, *cursors[index])};
            followers->count += 1;
        }
    }
    BK_ASSERT(followers->count <= most);
    return true;
}

void bk_vim_followers_go(bk_vim_window *window, const bk_vim_followers *followers) {
    const uint32_t size = bk_vim_size(window);
    BK_ASSERT(followers->all != NULL);
    BK_ASSERT(followers->count > 0 || !window->jump_mark.is_set);
    for (uint32_t index = 0; index < followers->count; index += 1) {
        const bk_vim_follower *follower = &followers->all[index];
        const uint32_t place = follower->place < size ? follower->place : size;
        if (follower->cursor != NULL) *follower->cursor = place;
        if (follower->mark == NULL) continue;
        // One that is right already keeps its anchor.
        if (bk_vim_mark_place(window, follower->mark) == place) continue;
        bk_vim_mark_set(window, follower->mark, place);
    }
}

void bk_vim_moved_keep(const bk_vim_window *window, const bk_vim_lines_moved *moved) {
    const uint32_t tag = window->change_tag;
    BK_ASSERT(tag != 0);
    BK_ASSERT(moved->bytes > 0);
    window->buffer->undo_moved[tag % BK_VIM_UNDO_MOVED] = (bk_vim_undo_moved){
        .tag = tag, .moved = *moved};
}

bool bk_vim_moved_of(
    const bk_vim_window *window, uint32_t tag, bool is_redo, bk_vim_lines_moved *moved) {
    const bk_vim_undo_moved *found = &window->buffer->undo_moved[tag % BK_VIM_UNDO_MOVED];
    if (tag == 0 || found->tag != tag) return false;
    *moved = found->moved;
    BK_ASSERT(moved->bytes > 0);
    if (is_redo) return true;
    // The other way round.
    const bool goes_up = moved->to <= moved->start;
    BK_ASSERT(goes_up || moved->to >= moved->start + moved->bytes);
    moved->to = goes_up ? moved->start + moved->bytes : moved->start;
    moved->start = goes_up ? found->moved.to : found->moved.to - moved->bytes;
    return true;
}

void bk_vim_marks_clear(bk_vim_window *window) {
    bk_vim_buffer *buffer = window->buffer;
    BK_ASSERT(buffer != NULL);
    BK_ASSERT(buffer->document != NULL);
    for (uint32_t index = 0; index < BK_VIM_MARKS; index += 1) {
        bk_vim_mark_clear(window, &buffer->marks[index]);
    }
    for (uint32_t index = 0; index < BK_VIM_MARK_SPECIALS; index += 1) {
        bk_vim_mark_clear(window, &buffer->specials[index]);
    }
    bk_vim_changes_clear(window);
    buffer->visual.is_set = false;
}

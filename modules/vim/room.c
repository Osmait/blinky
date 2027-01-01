#define BLK_UNSTABLE
#include "vim/room.h"

#include "base/assert.h"
#include "base/memory.h"
#include "base/seen.h"

#include "blinky.h"
#include "blinky_vim.h"
#include "vim/edits.h"
#include "vim/events.h"
#include "vim/jumps.h"
#include "vim/kept.h"
#include "vim/lines.h"
#include "vim/scratch.h"
#include "vim/structs.h"

#include <stdbool.h>
#include <stddef.h>
#include <stdint.h>

/// What a key may do after its first edit, but for the ones that ask for more.
#define MORE_EDITS 8U
#define MORE_BYTES 1024U
/// The most that the document lets ask for.
#define EDITS_MAX 65535U
#define BYTES_MAX (UINT32_MAX / 4U)
/// What an operator may write in a line besides its letters, as an indentation or a comment.
#define ROW_BYTES 32U

void bk_vim_room_open(bk_vim_window *window, const bk_vim_typed *key) {
    struct blk_vim *vim = window->vim;
    bk_vim_room *room = &vim->room;
    BK_ASSERT(!room->is_open);
    BK_ASSERT(key != NULL || vim->frames_count > 0);
    bk_memory_copy(&room->window, window, sizeof(*window));
    bk_memory_copy(room->frames, vim->frames, (uint64_t)vim->frames_count * sizeof(bk_vim_frame));
    room->frames_count = vim->frames_count;
    room->keys_count = vim->typeahead.count;
    room->has_key = key != NULL;
    if (key != NULL) room->key = *key;
    room->recorded = vim->recorded;
    room->recorded_last = vim->recorded_last;
    room->repeat = vim->repeat;
    room->repeat_next = vim->repeat_next;
    room->area = vim->area;
    room->area_keys = vim->area_keys;
    room->is_repeat_recording = vim->is_repeat_recording;
    room->repeat_window = vim->repeat_window;
    room->clipboard_is_fresh = vim->clipboard_is_fresh;
    room->block_window = vim->block_window;
    // What the app said is for all of the command, and it is not done while there are frames, nor
    // while there are keys that no person typed: the letters of a register, or of a mapping (#800).
    const bool goes_on = vim->frames_count > 0 || (key != NULL && !key->is_typed);
    room->is_last = room->is_last_next || (room->is_last && goes_on);
    room->is_last_next = false;
    room->is_refused = room->is_refused_next;
    room->is_refused_next = false;
    room->reg = 0;
    room->jumps.is_kept = false;
    room->has_pattern = false;
    room->offset = vim->search.offset;
    room->is_forward = vim->search.is_forward;
    room->is_asked = false;
    room->has_edits = false;
    room->is_lacking = false;
    room->has_said = false;
    vim->events.unit_count = 0;
    room->lack = BK_VIM_LACK_NONE;
    room->is_open = true;
}

void bk_vim_room_keep_pattern(struct blk_vim *vim) {
    bk_vim_room *room = &vim->room;
    const bk_vim_text pattern = bk_vim_kept_text(&vim->search.pattern);
    BK_ASSERT(pattern.size <= BK_VIM_LINE_BYTES);
    if (!room->is_open || room->has_edits || room->has_pattern) return;
    if (pattern.size > 0) bk_memory_copy(room->pattern, pattern.bytes, pattern.size);
    room->pattern_size = pattern.size;
    const bk_vim_text slash = bk_vim_kept_text(&vim->search.slash);
    if (slash.size > 0) bk_memory_copy(room->slash, slash.bytes, slash.size);
    room->slash_size = slash.size;
    room->has_pattern = true;
}

static void room_restore_pattern(struct blk_vim *vim) {
    const bk_vim_room *room = &vim->room;
    vim->search.offset = room->offset;
    vim->search.is_forward = room->is_forward;
    if (!room->has_pattern) return;
    const bk_vim_text pattern = {.bytes = room->pattern, .size = room->pattern_size};
    const bk_vim_text slash = {.bytes = room->slash, .size = room->slash_size};
    const bool is_kept = bk_vim_kept_set(&vim->search.pattern, pattern) &&
                         bk_vim_kept_set(&vim->search.slash, slash);
    BK_ASSERT(is_kept); // It was there before.
    BK_ASSERT(vim->search.pattern.size == room->pattern_size);
}

/// The jumps are anchors: they are put again and not copied. What was said is shown until the unit
/// says it again, and its event goes, so an app hears it once.
static void room_restore(bk_vim_window *window) {
    struct blk_vim *vim = window->vim;
    bk_vim_room *room = &vim->room;
    bk_vim_window *before = &room->window;
    BK_ASSERT(before->id == window->id);
    BK_ASSERT(!room->has_edits);
    if (room->jumps.is_kept) bk_vim_jumps_restore(window);
    bk_memory_copy(before->jumps, window->jumps, sizeof(before->jumps));
    before->jumps_count = window->jumps_count;
    before->jump_at = window->jump_at;
    before->jump_mark = window->jump_mark;
    before->jump_mark_before = window->jump_mark_before;
    bk_memory_copy(before->selected_sides, window->selected_sides, sizeof(before->selected_sides));
    before->has_sides = window->has_sides;
    if (room->has_said) {
        before->message = window->message;
        before->message_level = window->message_level;
        before->message_stays = window->message_stays;
    }
    before->missing_bytes = window->missing_bytes;
    bk_memory_copy(window, before, sizeof(*window));
    bk_memory_copy(vim->frames, room->frames, (uint64_t)room->frames_count * sizeof(bk_vim_frame));
    vim->frames_count = room->frames_count;
    vim->typeahead.count = room->keys_count;
    vim->recorded = room->recorded;
    vim->recorded_last = room->recorded_last;
    vim->repeat = room->repeat;
    vim->repeat_next = room->repeat_next;
    vim->area = room->area;
    vim->area_keys = room->area_keys;
    vim->is_repeat_recording = room->is_repeat_recording;
    vim->repeat_window = room->repeat_window;
    vim->clipboard_is_fresh = room->clipboard_is_fresh;
    vim->block_window = room->block_window;
    vim->scratch.is_full = false;
    bk_vim_events_take_back(&vim->events);
    room_restore_pattern(vim);
    if (!room->has_key) return;
    BK_ASSERT(vim->typeahead.count < vim->typeahead.max); // It was there before.
    bk_vim_typed key = room->key;
    key.can_map = false; // The mappings already saw it.
    vim->typeahead.keys[vim->typeahead.count] = key;
    vim->typeahead.count += 1;
}

bool bk_vim_room_close(bk_vim_window *window) {
    struct blk_vim *vim = window->vim;
    bk_vim_room *room = &vim->room;
    BK_ASSERT(room->is_open);
    room->is_open = false;
    if (!room->is_lacking) return false;
    const bool is_clipboard = room->reg != 0;
    BK_ASSERT(is_clipboard || window->missing_bytes > 0);
    room->is_lacking = false;
    room_restore(window);
    const bk_vim_event event = {
        .request = is_clipboard ? BLK_VIM_REQUEST_CLIPBOARD_READ : BLK_VIM_REQUEST_ROOM,
        .reg = room->reg,
        .missing_bytes = is_clipboard ? 0U : window->missing_bytes};
    // A request that has no place is refused with its command.
    if (!bk_vim_request(window, &event, (bk_vim_text){0}, (bk_vim_text){0}, true)) {
        vim->scratch.is_full = true;
        return true;
    }
    vim->blocked.is_unit = true;
    return true;
}

void bk_vim_room_go_back(bk_vim_window *window) {
    const bk_vim_window *before = &window->vim->room.window;
    BK_ASSERT(!window->vim->room.is_open);
    if (before->id != window->id) return;
    if (before->version != bk_vim_version(window)) return;
    // The line of `:` moves the cursor while it is typed, and its end puts it back by itself.
    if (before->mode == BK_VIM_COMMAND_LINE || window->mode == BK_VIM_COMMAND_LINE) return;
    window->cursor = before->cursor;
    window->anchor = before->anchor;
    window->want = before->want;
    window->wants_again = before->wants_again;
    if (window->mode == BK_VIM_NORMAL) {
        window->cursor = bk_vim_byte_on_letter(window, bk_vim_place_of(window, window->cursor));
    }
    BK_ASSERT(window->cursor <= bk_vim_size(window));
}

/// Why the document refuses an edit, for the message. It is not full while a command in steps is
/// open, as a replacement of all.
static bk_vim_lack room_lack(blk_result result, const blk_answer *answer) {
    BK_ASSERT(result != BLK_OK);
    BK_ASSERT(answer != NULL);
    if (answer->missing_bytes > 0) return BK_VIM_LACK_ROOM;
    if (result != BLK_BUSY) return BK_VIM_LACK_STEPS;
    BK_SEEN(VIM_TEXT_BUSY);
    return BK_VIM_LACK_TURN;
}

/// The document says that a unit does not fit, or its author refuses it, with any answer: also with
/// BLK_INVALID. It can only wait if it changed nothing yet.
static void room_refused(bk_vim_window *window, blk_result result, const blk_answer *answer) {
    struct blk_vim *vim = window->vim;
    BK_ASSERT(vim != NULL);
    BK_ASSERT(vim->room.is_open);
    window->missing_bytes = answer->missing_bytes;
    vim->room.lack = room_lack(result, answer);
    vim->room.is_lacking = answer->missing_bytes > 0 && !vim->room.has_edits;
    vim->scratch.is_full = true;
}

/// Whether a person is writing in the text, and no command does it.
static bool room_is_typing(const bk_vim_window *window) {
    BK_ASSERT(window->mode <= BK_VIM_COMMAND_LINE);
    BK_ASSERT(window->vim->frames_count <= BK_VIM_FRAMES_MAX);
    if (window->vim->frames_count > 0) return false;
    return window->mode == BK_VIM_INSERT || window->mode == BK_VIM_REPLACE;
}

/// Whether an operator may write what it takes, and not only read it or take it away.
static bool room_writes(bk_vim_operator op) {
    BK_ASSERT(op != BK_VIM_OP_NONE);
    BK_ASSERT(op <= BK_VIM_OP_ACTION);
    if (op == BK_VIM_OP_DELETE || op == BK_VIM_OP_CHANGE || op == BK_VIM_OP_YANK) return false;
    return op != BK_VIM_OP_MISSING;
}

static blk_result room_look(const bk_vim_window *window, const blk_command *command, uint64_t edits,
    uint64_t bytes, blk_answer *answer) {
    BK_ASSERT(command->count > 0);
    BK_ASSERT(edits > 0);
    const uint32_t more_edits = edits < EDITS_MAX ? (uint32_t)edits : EDITS_MAX;
    const uint64_t more_bytes = bytes < BYTES_MAX ? bytes : BYTES_MAX;
    *answer = (blk_answer){.size = sizeof(*answer)};
    const blk_result result = blk_document_edit_room(
        window->buffer->document, command, more_edits, more_bytes, answer);
    bk_vim_letters_moved(window->vim);
    return result;
}

bool bk_vim_room_may_write(bk_vim_window *window) {
    blk_editor_settings settings = {.size = sizeof(settings)};
    BK_ASSERT(window->editor != NULL);
    const blk_result got = blk_editor_settings_get(window->editor, &settings);
    BK_ASSERT(got == BLK_OK);
    if ((settings.flags & BLK_SETTING_READ_ONLY) == 0) return true;
    BK_SEEN(VIM_READ_ONLY);
    window->vim->room.lack = BK_VIM_LACK_LEAVE;
    window->vim->scratch.is_full = true;
    return false;
}

bool bk_vim_room_refused(bk_vim_window *window) {
    struct blk_vim *vim = window->vim;
    BK_ASSERT(vim->room.lack <= BK_VIM_LACK_LEAVE);
    if (!vim->scratch.is_full || vim->room.lack != BK_VIM_LACK_LEAVE) return false;
    BK_ASSERT(!vim->room.is_lacking);
    vim->scratch.is_full = false;
    vim->room.lack = BK_VIM_LACK_NONE;
    bk_vim_fail(
        window, BK_VIM_TEXT("E21: Cannot make changes, 'modifiable' is off"), (bk_vim_text){0});
    return true;
}

/// Whether the next edit is the first one of a unit, and nobody asked for it.
static bool room_has_question(const bk_vim_room *room) {
    BK_ASSERT(!room->is_lacking || room->is_open);
    BK_ASSERT(!room->is_asked || !room->is_lacking);
    return room->is_open && !room->is_asked && !room->has_edits && !room->is_last;
}

static bool room_question(
    bk_vim_window *window, const blk_command *command, uint64_t edits, uint64_t bytes) {
    struct blk_vim *vim = window->vim;
    bk_vim_room *room = &vim->room;
    if (vim->scratch.is_full || !bk_vim_room_may_write(window)) return false;
    BK_ASSERT(!room->is_lacking);
    if (!room_has_question(room)) return true;
    // The operator of `gU:` comes after the line, when what the line wrote cannot be taken back.
    const bool has_operator = window->held.is_held && room_writes(window->held.pending.op);
    const uint64_t rows = has_operator ? 2U * (bk_vim_rows(window) + edits) : 0U;
    const uint64_t written = has_operator ? 2U * (bk_vim_size(window) + bytes) : 0U;
    blk_answer answer;
    blk_result result = room_look(
        window, command, edits + rows, bytes + written + (rows * ROW_BYTES), &answer);
    // It is only a guess of the most that it may need, so it refuses nothing.
    if (has_operator && result == BLK_LIMIT_REACHED && answer.missing_bytes == 0) {
        result = room_look(window, command, edits, bytes, &answer);
    }
    const bool lacks_steps = result == BLK_LIMIT_REACHED && answer.missing_bytes == 0;
    if (lacks_steps && window->change_depth > 0 && window->change_is_joined) {
        bk_vim_change_again(window);
        blk_command own = *command;
        own.flags &= ~BLK_COMMAND_CONTINUES;
        result = room_look(window, &own, edits, bytes, &answer);
    }
    room->is_asked = result == BLK_OK;
    if (result == BLK_LIMIT_REACHED && answer.missing_bytes == 0 && room_is_typing(window)) {
        // Its step of undo has no place for more. Who types goes on, and forgets it.
        room->is_last = true;
        return true;
    }
    if (result != BLK_OK) room_refused(window, result, &answer);
    return result == BLK_OK;
}

void bk_vim_room_step(bk_vim_window *window, uint64_t edits) {
    const blk_edit nothing = {.text = NULL};
    BK_ASSERT(edits > 0);
    if (window->change_depth == 0 || !window->change_is_joined) return;
    // The document is asked once before the first edit, and that question does this too.
    if (room_has_question(&window->vim->room)) return;
    BK_ASSERT(window->change_has_edits);
    const blk_command command = {
        .size = sizeof(command), .flags = BLK_COMMAND_CONTINUES, .edits = &nothing, .count = 1};
    // It is better to cut before a command than in the middle of it.
    const uint64_t more = window->change_has_own ? edits : edits + MORE_EDITS;
    blk_answer answer;
    const blk_result result = room_look(window, &command, more, 0, &answer);
    if (result == BLK_LIMIT_REACHED && answer.missing_bytes == 0) bk_vim_change_again(window);
}

/// After the app said that it has no more, a command of several edits is done only if all of them
/// fit. What is typed goes on in any case.
static bool room_fits_without(
    bk_vim_window *window, const blk_command *command, uint64_t edits, uint64_t bytes) {
    bk_vim_room *room = &window->vim->room;
    BK_ASSERT(!room->is_lacking);
    if (!room->is_open || !room->is_last || room->has_edits) return true;
    if (room_is_typing(window) || window->vim->scratch.is_full) return true;
    blk_answer answer;
    const blk_result result = room_look(window, command, edits, bytes, &answer);
    // BLK_LIMIT_REACHED, or BLK_SNAPSHOT_HOLDS_MEMORY if what lacks is of a snapshot.
    if (result == BLK_OK || answer.missing_bytes == 0) return true;
    window->missing_bytes = answer.missing_bytes;
    room->lack = BK_VIM_LACK_ROOM;
    window->vim->scratch.is_full = true;
    BK_ASSERT(!room->is_lacking); // It does not wait: the app already answered.
    return false;
}

bool bk_vim_room_ask(bk_vim_window *window, uint64_t edits, uint64_t bytes) {
    const blk_edit nothing = {.text = NULL};
    bk_vim_room_step(window, edits);
    // The edits that come go in the step of undo of the change that is open, if it has some.
    const blk_command command = {.size = sizeof(command),
        .flags = window->change_has_edits ? BLK_COMMAND_CONTINUES : 0U,
        .edits = &nothing,
        .count = 1};
    BK_ASSERT(window->buffer != NULL);
    BK_ASSERT(edits > 0);
    if (!room_fits_without(window, &command, edits, bytes)) return false;
    return room_question(window, &command, edits + MORE_EDITS, bytes + MORE_BYTES);
}

bool bk_vim_room_fits(bk_vim_window *window, const blk_command *command) {
    BK_ASSERT(command->count > 0);
    BK_ASSERT(command->edits != NULL);
    return room_question(window, command, MORE_EDITS, MORE_BYTES);
}

uint32_t bk_vim_room_flags(const bk_vim_window *window) {
    const bk_vim_room *room = &window->vim->room;
    BK_ASSERT(window->mode <= BK_VIM_COMMAND_LINE);
    BK_ASSERT(!room->is_lacking);
    if (!room->is_open || room->has_edits) return BLK_COMMAND_FORGETS;
    // Who types goes on also if the app has no more room, as in any editor.
    const bool is_typing = window->mode == BK_VIM_INSERT || window->mode == BK_VIM_REPLACE;
    return room->is_last && is_typing ? BLK_COMMAND_FORGETS : 0U;
}

void bk_vim_room_said(bk_vim_window *window, blk_result result, const blk_answer *answer) {
    struct blk_vim *vim = window->vim;
    BK_ASSERT(answer != NULL);
    BK_ASSERT(window->buffer != NULL);
    if (result == BLK_OK) {
        vim->room.has_edits = true;
        window->buffer->is_almost_full = answer->is_almost_full != 0;
        return;
    }
    window->missing_bytes = answer->missing_bytes;
    vim->room.lack = room_lack(result, answer);
    vim->scratch.is_full = true;
}

bk_vim_room_undo bk_vim_room_ask_undo(bk_vim_window *window, bool is_redo) {
    const bk_vim_room *room = &window->vim->room;
    BK_ASSERT(window->buffer != NULL);
    BK_ASSERT(!room->is_lacking);
    if (!bk_vim_room_may_write(window)) return BK_VIM_UNDO_WAITS;
    if (!room->is_open || (room->is_last && !room->has_edits)) return BK_VIM_UNDO_FITS;
    blk_answer answer = {.size = sizeof(answer)};
    const blk_result result = blk_document_undo_room(
        window->buffer->document, is_redo ? 1U : 0U, &answer);
    bk_vim_letters_moved(window->vim);
    if (result == BLK_OK || answer.missing_bytes == 0) return BK_VIM_UNDO_FITS;
    if (room->has_edits) return BK_VIM_UNDO_LATER;
    room_refused(window, result, &answer);
    return BK_VIM_UNDO_WAITS;
}

bool bk_vim_room_has_clipboard(bk_vim_window *window, uint32_t reg) {
    struct blk_vim *vim = window->vim;
    bk_vim_room *room = &vim->room;
    BK_ASSERT(reg == '+' || reg == '*');
    BK_ASSERT(room->is_open);
    if (vim->clipboard_is_fresh) return true;
    if (room->is_refused) return false; // The app said why.
    BK_ASSERT(!room->has_edits);
    room->reg = reg;
    room->is_lacking = true;
    vim->scratch.is_full = true;
    return false;
}

void bk_vim_room_refuse_clipboard(struct blk_vim *vim) {
    BK_ASSERT(!vim->room.is_open);
    BK_ASSERT(vim->blocked.number == 0);
    vim->room.is_refused_next = true;
}

void bk_vim_room_answered(struct blk_vim *vim, bool is_last) {
    BK_ASSERT(!vim->room.is_open);
    BK_ASSERT(vim->blocked.number == 0);
    vim->room.is_last_next = is_last;
}

void bk_vim_room_explain(bk_vim_window *window) {
    const bk_vim_lack lack = window->vim->room.lack;
    BK_ASSERT(!window->vim->scratch.is_full);
    BK_ASSERT(lack < BK_VIM_LACK_LEAVE); // `bk_vim_room_refused` says that one.
    window->vim->room.lack = BK_VIM_LACK_NONE;
    if (lack == BK_VIM_LACK_ROOM) {
        bk_vim_say(window, BK_VIM_FAILS, BK_VIM_TEXT("The document has no room for it"));
    } else if (lack == BK_VIM_LACK_TURN) {
        bk_vim_say(window, BK_VIM_FAILS, BK_VIM_TEXT("Something else is writing in the text"));
    } else if (lack == BK_VIM_LACK_STEPS) {
        bk_vim_say(window, BK_VIM_FAILS, BK_VIM_TEXT("Too many changes for one step of undo"));
    } else {
        bk_vim_say(window, BK_VIM_FAILS, BK_VIM_TEXT("Too large for one command"));
    }
}

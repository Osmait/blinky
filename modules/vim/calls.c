// The functions of `blinky_vim.h` that do or say something of a window.
#define BLK_UNSTABLE
#include "vim/calls.h"

#include "base/assert.h"
#include "base/seen.h"
#include "base/utf8.h"

#include "blinky.h"
#include "blinky_vim.h"
#include "vim/app_structs.h"
#include "vim/edits.h"
#include "vim/events.h"
#include "vim/ex.h"
#include "vim/follow.h"
#include "vim/insert.h"
#include "vim/key.h"
#include "vim/line.h"
#include "vim/lines.h"
#include "vim/notation.h"
#include "vim/operators.h"
#include "vim/registers.h"
#include "vim/room.h"
#include "vim/run.h"
#include "vim/scratch.h"
#include "vim/structs.h"
#include "vim/typeahead.h"

#include <stdbool.h>
#include <stddef.h>
#include <stdint.h>

_Static_assert(BLK_VIM_MAP_LINE == BK_VIM_MAP_LINE, "the same numbers");
_Static_assert(BLK_VIM_KEY_F1 == BK_VIM_KEY_F1, "the same numbers");
_Static_assert(BLK_VIM_SUPER == BK_VIM_SUPER, "the same numbers");
_Static_assert((uint32_t)BLK_VIM_COMMAND_LINE == (uint32_t)BK_VIM_COMMAND_LINE, "the same numbers");
_Static_assert((uint32_t)BLK_VIM_BLOCK == (uint32_t)BK_VIM_BLOCK, "the same numbers");

bk_vim_window *bk_vim_call_window(struct blk_vim *vim, uint32_t number) {
    BK_ASSERT(vim != NULL);
    BK_ASSERT(vim->windows != NULL);
    if (number == 0 || number > vim->windows_max) return NULL;
    bk_vim_letters_moved(vim); // The app may have asked for room since the last call.
    bk_vim_window *window = &vim->windows[number - 1U];
    return window->buffer == NULL ? NULL : window;
}

blk_result bk_vim_call_end(bk_vim_window *window) {
    BK_ASSERT(window != NULL);
    BK_ASSERT(window->buffer != NULL);
    return bk_vim_run_end(window);
}

bool bk_vim_call_text(blk_piece piece, uint32_t bytes_max, bk_vim_text *text) {
    if (piece.text == NULL && piece.text_bytes > 0) return false;
    if (piece.text_bytes > bytes_max) return false;
    BK_ASSERT(text != NULL);
    BK_ASSERT(bytes_max < UINT32_MAX);
    *text = (bk_vim_text){.bytes = piece.text, .size = (uint32_t)piece.text_bytes};
    return piece.text_bytes == 0 || bk_utf8_is_valid(piece.text, piece.text_bytes);
}

/// The keys of another window may only wait for a mapping, which ends now.
static blk_result calls_start(bk_vim_window *window, uint64_t time_ms) {
    struct blk_vim *vim = window->vim;
    BK_ASSERT(window->buffer != NULL);
    // Also with no key after the command that asked: what waits for its answer is done there.
    if (vim->blocked.number != 0 && vim->blocked.window != window->id) return BLK_BUSY;
    if (vim->keys_window != 0 && vim->keys_window != window->id) {
        if (vim->blocked.number != 0 || !vim->waits_mapping) return BLK_BUSY; // As in a `:g`.
        bk_vim_window *other = &vim->windows[vim->keys_window - 1U];
        BK_ASSERT(vim->waits_mapping);
        bk_vim_run_resume(other, time_ms);
        bk_vim_run(vim, true);
        // What does not fit there is said there, and the key of here is not lost with it.
        if (bk_vim_run_end(other) != BLK_OK) BK_SEEN(VIM_OTHER_IS_FULL);
        // The mapping may have asked something, of the app or of who types.
        if (vim->blocked.number != 0 || vim->keys_window != 0) return BLK_BUSY;
    }
    bk_vim_run_start(window, time_ms);
    vim->time_key_ms = time_ms;
    return BLK_OK;
}

static blk_result calls_key(bk_vim_window *window, uint32_t key, uint64_t time_ms) {
    struct blk_vim *vim = window->vim;
    window->is_unhandled = false;
    const blk_result started = calls_start(window, time_ms);
    if (started != BLK_OK) return started;
    BK_ASSERT(window->buffer != NULL);
    vim->keys_window = window->id;
    window->is_unhandled = false;
    if (!bk_vim_type_last(vim, &key, 1, (bk_vim_typed){.can_map = true, .is_typed = true})) {
        return BLK_LIMIT_REACHED;
    }
    bk_vim_run(vim, false);
    BK_ASSERT(vim->blocked.number != 0 || vim->waits_mapping || vim->typeahead.count == 0);
    return bk_vim_run_end(window);
}

/// A key that writes a letter, or deletes the one before: the proposals of the editor hear it as if
/// the editor did it. False if it is another key, and then nobody ends it.
static bool calls_typing_start(const bk_vim_window *window, uint32_t key) {
    if (window->mode != BK_VIM_INSERT || window->vim->keys_window != 0) return false;
    if (window->vim->blocked.number != 0) return false; // It waits, or it is refused.
    const bool deletes = key == (uint32_t)BK_VIM_KEY_BACKSPACE;
    if (!deletes && !bk_vim_key_is_letter(key)) return false;
    uint8_t bytes[4];
    const uint64_t size = deletes ? 0 : bk_utf8_write(key, bytes);
    BK_ASSERT(size <= sizeof(bytes));
    BK_ASSERT(window->editor != NULL);
    const blk_piece text = {.text = bytes, .text_bytes = size};
    return blk_editor_typing_start(window->editor, text) == BLK_OK;
}

blk_result blk_vim_key(
    blk_vim *vim, uint32_t window_number, uint32_t key, uint64_t time_ms, uint32_t *is_unused) {
    bk_vim_window *window = bk_vim_call_window(vim, window_number);
    if (is_unused != NULL) *is_unused = 0;
    const uint32_t letter = key & ~(uint32_t)BK_VIM_MODIFIERS;
    if (window == NULL || letter > (uint32_t)BK_VIM_KEY_F12) return BLK_INVALID;
    if (letter >= 0xD800U && letter <= 0xDFFFU) return BLK_INVALID; // Half of a pair of UTF-16.
    const uint32_t own = bk_vim_key_normal(key);
    const bool is_typing = calls_typing_start(window, own);
    const blk_result done = calls_key(window, own, time_ms);
    if (is_unused != NULL) *is_unused = window->is_unhandled ? 1U : 0U;
    window->is_unhandled = false;
    if (is_typing) blk_editor_typing_end(window->editor);
    BK_ASSERT(done != BLK_OK || window->buffer != NULL);
    return done;
}

/// A macro types the letters of a text, and they close no pair then either.
static void calls_record(struct blk_vim *vim, bk_vim_text text) {
    BK_ASSERT(vim->recording != 0);
    BK_ASSERT(text.bytes != NULL || text.size == 0);
    if (vim->closes_pairs) bk_vim_record_key(&vim->recorded, BK_VIM_KEY_PASTE_START);
    bk_vim_record_literal(&vim->recorded, text);
    if (vim->closes_pairs) bk_vim_record_key(&vim->recorded, BK_VIM_KEY_PASTE_END);
}

/// A text for an insert. It may have to wait for room, so the loop writes it.
static blk_result calls_write(bk_vim_window *window, bk_vim_text text) {
    struct blk_vim *vim = window->vim;
    BK_ASSERT(vim->frames_count == 0);
    BK_ASSERT(vim->typeahead.count == 0);
    const bk_vim_scratch before = vim->scratch;
    bk_vim_frame frame = {
        .kind = BK_VIM_FRAME_TEXT, .command = bk_vim_text_keep(&vim->scratch, text)};
    if (vim->scratch.is_full) { // It is as large as the room of the key, and cannot wait there.
        vim->scratch = before;
        if (!bk_vim_insert_text(window, text)) bk_vim_ring(window);
        return bk_vim_run_end(window);
    }
    const bool is_open = bk_vim_frame_push(window, &frame);
    BK_ASSERT(is_open);
    bk_vim_run(vim, false);
    return bk_vim_run_end(window);
}

blk_result blk_vim_text(blk_vim *vim, uint32_t window_number, blk_piece text, uint64_t time_ms) {
    bk_vim_window *window = bk_vim_call_window(vim, window_number);
    bk_vim_text own = {0};
    if (window == NULL || !bk_vim_call_text(text, vim->scratch.size, &own)) return BLK_INVALID;
    const blk_result started = calls_start(window, time_ms);
    if (started != BLK_OK) return started;
    const bool inserts = window->mode == BK_VIM_INSERT || window->mode == BK_VIM_REPLACE;
    // A question, a CTRL-R and all that waits for a letter there take the ones of the text.
    const bool is_line = bk_vim_run_map_mode(window) == BK_VIM_MAP_LINE;
    BK_ASSERT(vim->keys_window == 0 || vim->keys_window == window->id);
    own = bk_vim_text_breaks(&vim->scratch, own, false);
    if (vim->scratch.is_full) return bk_vim_run_end(window);
    if (vim->keys_window == 0 && (inserts || is_line)) {
        if (vim->recording != 0) calls_record(vim, own);
        bk_vim_change_typed(window);
        if (inserts) return calls_write(window, own);
        if (!bk_vim_line_text(window, own)) bk_vim_ring(window);
        return bk_vim_run_end(window);
    }
    bk_vim_keys keys = bk_vim_keys_open(&vim->scratch);
    uint32_t at = 0;
    while (at < own.size) {
        const uint32_t point = bk_utf8_point(own.bytes + at);
        bk_vim_keys_add(&keys, point);
        at += bk_utf8_point_bytes(point);
    }
    const bk_vim_typed as = {.can_map = true, .is_typed = true};
    if (vim->scratch.is_full || !bk_vim_type_last(vim, keys.all, keys.count, as)) {
        (void)bk_vim_run_end(window);
        return BLK_LIMIT_REACHED;
    }
    vim->keys_window = window->id;
    bk_vim_run(vim, false);
    return bk_vim_run_end(window);
}

blk_result blk_vim_keys(
    blk_vim *vim, uint32_t window_number, blk_piece keys, uint32_t flags, uint64_t time_ms) {
    bk_vim_window *window = bk_vim_call_window(vim, window_number);
    bk_vim_text text = {0};
    if (window == NULL || !bk_vim_call_text(keys, vim->scratch.size, &text)) return BLK_INVALID;
    if ((flags & ~(BLK_VIM_KEYS_MAP | BLK_VIM_KEYS_FIRST)) != 0) return BLK_UNSUPPORTED;
    const blk_result started = calls_start(window, time_ms);
    if (started != BLK_OK) return started;
    bk_vim_keys read = bk_vim_keys_open(&vim->scratch);
    const bool makes_sense = bk_vim_notation_read(vim, text, &read);
    const bk_vim_typed as = {.can_map = (flags & BLK_VIM_KEYS_MAP) != 0, .is_typed = true};
    const bool is_first = (flags & BLK_VIM_KEYS_FIRST) != 0;
    bool fits = !vim->scratch.is_full;
    if (makes_sense && fits) {
        fits = is_first ? bk_vim_type_next(vim, read.all, read.count, as)
                        : bk_vim_type_last(vim, read.all, read.count, as);
    }
    if (!makes_sense || !fits) {
        (void)bk_vim_run_end(window);
        return fits ? BLK_INVALID : BLK_LIMIT_REACHED;
    }
    BK_ASSERT(read.count <= vim->typeahead.count);
    if (vim->typeahead.count > 0) vim->keys_window = window->id;
    bk_vim_run(vim, false);
    return bk_vim_run_end(window);
}

uint64_t blk_vim_wait_until(const blk_vim *vim) {
    BK_ASSERT(vim != NULL);
    if (!vim->waits_mapping || vim->blocked.number != 0 || !vim->options.has_timeout) {
        return UINT64_MAX;
    }
    BK_ASSERT(vim->keys_window != 0);
    const bk_vim_mode mode = vim->windows[vim->keys_window - 1U].mode;
    const bool inserts = mode == BK_VIM_INSERT || mode == BK_VIM_REPLACE;
    const uint32_t insert_wait = vim->options.insert_timeout_ms;
    const uint32_t wait = inserts && insert_wait != 0 ? insert_wait : vim->options.timeout_ms;
    return vim->time_key_ms > UINT64_MAX - wait ? UINT64_MAX : vim->time_key_ms + wait;
}

blk_result blk_vim_wait_end(blk_vim *vim, uint64_t time_ms) {
    BK_ASSERT(vim != NULL);
    if (blk_vim_wait_until(vim) == UINT64_MAX || time_ms < blk_vim_wait_until(vim)) {
        return BLK_NOTHING_TO_DO;
    }
    BK_ASSERT(vim->keys_window != 0);
    bk_vim_window *window = &vim->windows[vim->keys_window - 1U];
    bk_vim_run_resume(window, time_ms);
    bk_vim_run(vim, true);
    return bk_vim_run_end(window);
}

blk_result blk_vim_escape(blk_vim *vim, uint32_t window_number, uint64_t time_ms) {
    bk_vim_window *window = bk_vim_call_window(vim, window_number);
    if (window == NULL) return BLK_INVALID;
    bk_vim_run_forget_all(vim);
    window->held.is_held = false;
    bk_vim_room_answered(vim, false);
    bk_vim_run_start(window, time_ms);
    bk_vim_run_to_normal(window);
    BK_ASSERT(window->change_depth == 0);
    BK_ASSERT(window->mode == BK_VIM_NORMAL);
    BK_ASSERT(vim->typeahead.count == 0);
    return bk_vim_run_end(window);
}

blk_result blk_vim_window_follow(blk_vim *vim, uint32_t window_number, uint32_t is_jump) {
    bk_vim_window *window = bk_vim_call_window(vim, window_number);
    if (window == NULL) return BLK_INVALID;
    vim->scratch.is_full = false;
    bk_vim_events_clean(&vim->events);
    const bool is_still = is_jump == 0 && bk_vim_follow_is_still(window);
    bk_vim_follow(window, (bk_vim_told){.is_told = true, .is_jump = is_jump != 0});
    BK_ASSERT(window->cursor <= bk_vim_size(window));
    BK_ASSERT(window->anchor <= bk_vim_size(window));
    return bk_vim_run_end_told(window, is_still);
}

/// The answer to a request that nothing waits for: only its message says something. `shown` is the
/// window that the app says, or NULL.
static blk_result calls_told(struct blk_vim *vim, uint32_t request_number, bk_vim_window *shown,
    uint32_t level, bk_vim_text message) {
    BK_ASSERT(level == BK_VIM_SAYS || level == BK_VIM_FAILS);
    BK_ASSERT(vim->request_next > 0);
    if (request_number == 0 || request_number >= vim->request_next) return BLK_INVALID;
    const bk_vim_asked *asked = &vim->asked[request_number % BK_VIM_ASKED];
    if (asked->number != request_number || message.size == 0) return BLK_OK;
    bk_vim_window *there = shown != NULL ? shown : bk_vim_call_window(vim, asked->window);
    if (there != NULL) bk_vim_say(there, level, message);
    return BLK_OK;
}

/// What the app gave of the clipboard is in its register. With `fits` it is not too large for it.
static void calls_clipboard(
    struct blk_vim *vim, const bk_vim_blocked *blocked, bk_vim_register_text kept, bool fits) {
    bk_vim_register_text now = {0};
    BK_ASSERT(blocked->request == BLK_VIM_REQUEST_CLIPBOARD_READ);
    BK_ASSERT(kept.kind <= BK_VIM_BLOCK);
    // A clipboard does not say how wide a block is, but the one that was written here is known.
    if (bk_vim_register_read(&vim->registers, blocked->reg, &now) && now.kind == kept.kind &&
        bk_vim_text_is(now.text, kept.text)) {
        kept.width = now.width;
    }
    if (!fits || !bk_vim_register_write(&vim->registers, blocked->reg, &kept)) {
        vim->scratch.is_full = true;
    }
    // Or the command that asked for it is not there any more.
    vim->clipboard_is_fresh = blocked->is_unit || blocked->keys_again > 0;
}

/// Whether what waited for an answer goes on in the window that the app says. The clipboard and the
/// room are for the command that asked, and that one is in its middle.
static bool calls_goes(const bk_vim_blocked *blocked) {
    BK_ASSERT(blocked->number != 0);
    BK_ASSERT(blocked->window != 0);
    return blocked->request == BLK_VIM_REQUEST_COMMAND ||
           blocked->request == BLK_VIM_REQUEST_ACTION;
}

blk_result blk_vim_answer(
    blk_vim *vim, uint32_t request_number, const blk_vim_reply *reply, uint64_t time_ms) {
    BK_ASSERT(vim != NULL);
    BK_ASSERT(reply != NULL);
    blk_vim_reply own = {0};
    bk_vim_text text = {0};
    bk_vim_text message = {0};
    const blk_result known = bk_app_vim_reply_read(&own, reply);
    if (known != BLK_OK) return known;
    if (own.reserved != 0 || own.reserved_more != 0) return BLK_UNSUPPORTED;
    if (own.text_kind > BLK_VIM_BLOCK) return BLK_UNSUPPORTED;
    // One that does not fit ends what waits for it, as if it were too large for the command.
    const bool fits = own.text.text_bytes <= vim->registers.room;
    if (fits && !bk_vim_call_text(own.text, vim->registers.room, &text)) return BLK_INVALID;
    if (!bk_vim_call_text(own.message, vim->scratch.size, &message)) return BLK_INVALID;
    bk_vim_window *shown = bk_vim_call_window(vim, own.window_number);
    if (own.window_number != 0 && shown == NULL) return BLK_INVALID;
    const uint32_t level = own.is_failed != 0 ? BK_VIM_FAILS : BK_VIM_SAYS;
    if (request_number == 0 || request_number != vim->blocked.number) {
        return calls_told(vim, request_number, shown, level, message);
    }
    bk_vim_window *asked = &vim->windows[vim->blocked.window - 1U];
    bk_vim_run_resume(asked, time_ms); // A click before the answer finds what still waits for it.
    asked->missing_bytes = 0;
    if (own.is_failed != 0) bk_vim_run_forget_asked(asked);
    const bk_vim_blocked blocked = vim->blocked;
    vim->blocked = (bk_vim_blocked){0};
    bk_vim_window *window = shown != NULL && calls_goes(&blocked) ? shown : asked;
    if (window != asked) bk_vim_run_go(asked, window);
    if (message.size > 0) bk_vim_say(window, level, message);
    if (blocked.request == BLK_VIM_REQUEST_ROOM) {
        bk_vim_room_answered(vim, own.is_failed != 0);
    } else if (own.is_failed != 0 && blocked.is_unit) {
        bk_vim_room_refuse_clipboard(vim);
    } else if (own.is_failed != 0) {
        bk_vim_run_refuse(window, &blocked);
    } else if (blocked.request == BLK_VIM_REQUEST_CLIPBOARD_READ) {
        const bk_vim_register_text kept = {.text = bk_vim_text_breaks(&vim->scratch, text, false),
            .kind = (bk_vim_kind)own.text_kind};
        calls_clipboard(vim, &blocked, kept, fits);
    }
    vim->keys_window = window->id;
    if (calls_goes(&blocked)) bk_vim_insert_after_command(window); // It was the one of a CTRL-O.
    bk_vim_run(vim, false);
    const blk_result done = bk_vim_run_end(window);
    const blk_result left = window != asked ? bk_vim_run_end(asked) : BLK_OK;
    return done != BLK_OK ? done : left;
}

/// The options of a window while the command of another one waits, which finds all the rest as it
/// left it: the keys that it has, its frames and the register of `@:`.
static blk_result calls_set_local(bk_vim_window *window, bk_vim_text line, uint64_t time_ms) {
    BK_ASSERT(window->vim->blocked.number != 0 || window->vim->keys_window != 0);
    BK_ASSERT(window->vim->blocked.window != window->id);
    BK_SEEN(VIM_OPTIONS_WHILE_WAITING);
    bk_vim_run_resume(window, time_ms);
    const bool is_done = bk_vim_ex_set_local(window, line);
    const blk_result done = bk_vim_run_end(window);
    return done == BLK_OK && !is_done ? BLK_UNSUPPORTED : done;
}

blk_result blk_vim_command(blk_vim *vim, uint32_t window_number, blk_piece line, uint64_t time_ms) {
    bk_vim_window *window = bk_vim_call_window(vim, window_number);
    bk_vim_text text = {0};
    if (window == NULL || !bk_vim_call_text(line, BK_VIM_LINE_BYTES, &text)) return BLK_INVALID;
    const bool is_asking = window->mode == BK_VIM_COMMAND_LINE && window->line.is_confirm;
    if (is_asking || (vim->blocked.number != 0 && vim->blocked.window == window->id)) {
        return BLK_BUSY;
    }
    const blk_result started = calls_start(window, time_ms);
    // Here it is always the command of another window.
    if (started == BLK_BUSY && bk_vim_ex_is_set_local(window, text)) {
        return calls_set_local(window, text, time_ms);
    }
    if (started != BLK_OK) return started;
    BK_ASSERT(window->buffer != NULL);
    vim->keys_window = window->id;
    window->is_failed = false;
    window->line.has_area = false;
    bk_vim_change_typed(window); // As a line that a person typed.
    const bool wants_again = window->wants_again;
    window->command_want = bk_vim_want(window);
    window->wants_again = wants_again;
    if (!bk_vim_ex_open(window, text)) {
        bk_vim_ring(window);
        window->is_failed = true;
    }
    bk_vim_run(vim, false);
    const bool is_failed = window->is_failed;
    const blk_result done = bk_vim_run_end(window);
    return done == BLK_OK && is_failed ? BLK_UNSUPPORTED : done;
}

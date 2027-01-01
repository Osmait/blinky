#define BLK_UNSTABLE
#include "vim/run.h"
#include "vim/area_keys.h"

#include "base/assert.h"
#include "base/seen.h"

#include "blinky.h"
#include "blinky_vim.h"
#include "vim/edits.h"
#include "vim/events.h"
#include "vim/ex.h"
#include "vim/ex_parts.h"
#include "vim/folds.h"
#include "vim/follow.h"
#include "vim/insert.h"
#include "vim/insert_pairs.h"
#include "vim/insert_places.h"
#include "vim/jumps.h"
#include "vim/key.h"
#include "vim/line.h"
#include "vim/lines.h"
#include "vim/mappings.h"
#include "vim/normal.h"
#include "vim/pending.h"
#include "vim/room.h"
#include "vim/scratch.h"
#include "vim/screen.h"
#include "vim/side.h"
#include "vim/structs.h"
#include "vim/typeahead.h"
#include "vim/visual.h"

#include <stdbool.h>
#include <stddef.h>
#include <stdint.h>

/// Below this, the room of the key has what `:g` and `:normal` need.
static uint32_t run_scratch_kept(const struct blk_vim *vim) {
    BK_ASSERT(vim->frames_count <= BK_VIM_FRAMES_MAX);
    if (vim->frames_count == 0) return 0;
    const uint32_t used = vim->frames[vim->frames_count - 1U].scratch_used;
    BK_ASSERT(used <= vim->scratch.size);
    return used;
}

void bk_vim_run_resume(bk_vim_window *window, uint64_t time_ms) {
    struct blk_vim *vim = window->vim;
    BK_ASSERT(window->buffer != NULL);
    vim->time_ms = time_ms;
    bk_vim_letters_moved(vim); // The app may have asked for room since the last call.
    bk_vim_scratch_return(&vim->scratch, run_scratch_kept(vim));
    vim->scratch.is_full = false;
    // While it is asked for, it is still what lacks.
    if (vim->blocked.request != BLK_VIM_REQUEST_ROOM) window->missing_bytes = 0;
    bk_vim_events_clean(&vim->events);
    bk_vim_follow(window, (bk_vim_told){0});
    BK_ASSERT(window->version == bk_vim_version(window));
}

void bk_vim_run_start(bk_vim_window *window, uint64_t time_ms) {
    BK_ASSERT(window->vim != NULL);
    window->vim->keys_done = 0;
    bk_vim_run_resume(window, time_ms);
    BK_ASSERT(window->vim->keys_done == 0);
}

blk_result bk_vim_run_end(bk_vim_window *window) {
    BK_ASSERT(window->buffer != NULL);
    BK_ASSERT(window->editor != NULL);
    return bk_vim_run_end_told(window, false);
}

blk_result bk_vim_run_end_told(bk_vim_window *window, bool is_still) {
    struct blk_vim *vim = window->vim;
    (void)bk_vim_room_refused(window); // What is not of a unit, as Escape after a count.
    const bool was_full = vim->scratch.is_full;
    BK_ASSERT(window->buffer != NULL);
    vim->scratch.is_full = false;
    bk_vim_scratch_return(&vim->scratch, run_scratch_kept(vim));
    if (was_full) bk_vim_room_explain(window);
    bk_vim_follow_places(window); // Of a text, which is no key.
    bk_vim_line_held_waits(window);
    bk_vim_insert_command_waits(window);
    bk_vim_show(window);
    // A command that waits for room is in its middle, and it goes on from the same rows.
    const bool is_middle = vim->blocked.number != 0 && vim->blocked.request == BLK_VIM_REQUEST_ROOM;
    // Vim does it after a command and again when it paints, and the second time may still move it.
    const bool follows = !is_still && !is_middle;
    if (window->mode != BK_VIM_COMMAND_LINE && follows) bk_vim_screen_follow(window);
    if (follows) bk_vim_screen_reveal(window);
    bk_vim_tell(window);
    // An edit here ends the question of another window.
    for (uint32_t index = 0; index < vim->windows_max; index += 1) {
        bk_vim_window *other = &vim->windows[index];
        if (other->buffer != NULL && other->mode != other->mode_told) bk_vim_tell(other);
    }
    const bool is_full = was_full || vim->scratch.is_full;
    vim->scratch.is_full = false;
    bk_vim_scratch_return(&vim->scratch, run_scratch_kept(vim));
    BK_ASSERT(vim->scratch.used <= vim->scratch.size);
    return is_full ? BLK_LIMIT_REACHED : BLK_OK;
}

/// The commands that go on end where they are, and so does what they would do at their end.
static void run_drop_frames(struct blk_vim *vim) {
    BK_ASSERT(vim->frames_count <= BK_VIM_FRAMES_MAX);
    while (vim->frames_count > 0) {
        bk_vim_window *window = &vim->windows[vim->frames[vim->frames_count - 1U].window - 1U];
        BK_ASSERT(window->buffer != NULL);
        window->insert.is_repeating = false;
        window->held.is_held = false;
        bk_vim_frame_drop(vim);
    }
}

bool bk_vim_run_spend(bk_vim_window *window) {
    struct blk_vim *vim = window->vim;
    vim->keys_done += 1;
    BK_ASSERT(vim->keys_budget > 0);
    if (vim->keys_done <= vim->keys_budget) return true;
    bk_vim_type_clear(vim);
    run_drop_frames(vim);
    bk_vim_fail(window, BK_VIM_TEXT("E169: Command too recursive"), (bk_vim_text){0});
    BK_ASSERT(vim->typeahead.count == 0);
    return false;
}

uint32_t bk_vim_run_map_mode(const bk_vim_window *window) {
    const bk_vim_pending *pending = &window->pending;
    BK_ASSERT(window->mode <= BK_VIM_COMMAND_LINE);
    if (window->has_slash) return 0;
    if (window->mode == BK_VIM_INSERT || window->mode == BK_VIM_REPLACE) {
        const bk_vim_insert *insert = &window->insert;
        const bool is_free = !insert->is_literal && insert->paste == BK_VIM_PASTE_NONE;
        return is_free && insert->prefix == 0 ? BK_VIM_MAP_INSERT : 0U;
    }
    if (window->mode == BK_VIM_COMMAND_LINE) {
        const bk_vim_command_line *line = &window->line;
        const bool is_free = !line->is_literal && line->paste == BK_VIM_PASTE_NONE &&
                             line->letters_missing == 0;
        return is_free && !line->is_confirm ? BK_VIM_MAP_LINE : 0U;
    }
    if (pending->await != BK_VIM_AWAIT_NONE) return 0;
    if (pending->op != BK_VIM_OP_NONE) return BK_VIM_MAP_OPERATOR;
    BK_ASSERT(pending->force == 0);
    return bk_vim_is_visual(window->mode) ? BK_VIM_MAP_VISUAL : BK_VIM_MAP_NORMAL;
}

/// The keys that belong to the command that goes on now.
static bk_vim_typeahead run_keys(const struct blk_vim *vim) {
    const uint32_t frames = vim->frames_count;
    const uint32_t below = frames == 0 ? 0U : vim->frames[frames - 1U].keys_below;
    bk_vim_typeahead own = vim->typeahead;
    BK_ASSERT(below <= own.count);
    own.keys += below;
    own.count -= below;
    BK_ASSERT(own.count <= own.max);
    return own;
}

uint32_t bk_vim_run_next(const struct blk_vim *vim) {
    const bk_vim_typeahead keys = run_keys(vim);
    BK_ASSERT(keys.count <= vim->typeahead.count);
    return keys.count == 0 ? BK_VIM_NOWHERE : keys.keys[keys.count - 1U].key;
}

/// Vim looks for one key more after the letter of `f`, `t` and `r`, with the mappings. If one was
/// there it is gone with the command.
static void run_peek(bk_vim_window *window) {
    struct blk_vim *vim = window->vim;
    BK_ASSERT(window->is_peeking);
    window->is_peeking = false;
    const uint32_t mode = bk_vim_run_map_mode(window);
    const bk_vim_typeahead keys = run_keys(vim);
    if (keys.count == 0 || mode == 0) return;
    const bk_vim_map_found found = bk_vim_map_find(&vim->mappings, mode, &keys);
    if (found.place == BK_VIM_NOWHERE) return;
    if (found.may_be_longer) {
        for (uint32_t index = 0; index < keys.count; index += 1) {
            if (!keys.keys[index].can_map) return;
        }
    }
    BK_ASSERT(found.count <= keys.count);
    vim->typeahead.count -= found.count;
}

/// An error with a message ends each `:g` that it is in, after the command of this line. One that
/// only rings does not.
static void run_end_globals(struct blk_vim *vim) {
    BK_ASSERT(vim->frames_count <= BK_VIM_FRAMES_MAX);
    for (uint32_t index = 0; index < vim->frames_count; index += 1) {
        bk_vim_frame *frame = &vim->frames[index];
        BK_ASSERT(frame->window > 0);
        frame->has_failed = frame->has_failed || frame->kind == BK_VIM_FRAME_GLOBAL;
    }
}

/// The keys that were to come after the one that failed. If it was the rest of a command, that
/// command failed, and what was to come after it goes too.
static void run_drop_keys(struct blk_vim *vim) {
    BK_ASSERT(vim->frames_count <= BK_VIM_FRAMES_MAX);
    bk_vim_type_drop(vim);
    while (vim->frames_count > 0 && vim->frames[vim->frames_count - 1U].is_rest) {
        bk_vim_frame_drop(vim);
        bk_vim_type_drop(vim);
    }
}

void bk_vim_run_abort(bk_vim_window *window) {
    struct blk_vim *vim = window->vim;
    bk_vim_ring(window);
    BK_ASSERT(window->buffer != NULL);
    if (window->is_peeking) run_peek(window);
    bk_vim_pending_clear(window);
    // A key of a `:normal` that finds nothing ends that one, and the operator that waits for it
    // goes on. As in Vim, it does not if something was said.
    const bool is_inside = vim->frames_count > window->held.frames;
    const bool has_said = window->message.size > 0 && window->message_level == BK_VIM_FAILS;
    const bool is_quiet = bk_vim_type_is_quiet(vim);
    if (!is_quiet && (!is_inside || has_said)) window->held.is_held = false;
    if (!is_quiet && has_said) run_end_globals(vim);
    if (!is_quiet) run_drop_keys(vim);
    bk_vim_area_fails(window);
    BK_ASSERT(window->pending.keys_count == 0);
}

/// Records the keys that a mapping takes, as they were typed. What it does is not recorded, so the
/// macro goes by the mapping again.
static void run_record_mapped(
    struct blk_vim *vim, const bk_vim_typeahead *waiting, uint32_t count) {
    BK_ASSERT(count > 0);
    BK_ASSERT(count <= waiting->count);
    if (vim->recording == 0) return;
    for (uint32_t index = 0; index < count; index += 1) {
        const bk_vim_typed typed = waiting->keys[waiting->count - 1U - index];
        if (!typed.is_typed) continue;
        bk_vim_record_key(&vim->recorded, typed.key);
        vim->recorded_last += 1;
    }
}

typedef enum run_mapped {
    RUN_KEY,   // The next key is as it is.
    RUN_AGAIN, // A mapping took its place.
    RUN_WAITS, // One more key could make another mapping.
    RUN_ENDS,  // The mappings go round, or there is no room.
} run_mapped;

static run_mapped run_map(bk_vim_window *window, bool is_late) {
    struct blk_vim *vim = window->vim;
    const uint32_t mode = bk_vim_run_map_mode(window);
    bk_vim_typeahead waiting = run_keys(vim);
    BK_ASSERT(vim->typeahead.count > 0);
    if (mode == 0) return RUN_KEY;
    BK_ASSERT(waiting.count > 0);
    if (!waiting.keys[waiting.count - 1U].can_map) return RUN_KEY;
    // The zero of `10` is of the count, also with a mapping of `0`.
    const bool is_command = (mode & (BK_VIM_MAP_INSERT | BK_VIM_MAP_LINE)) == 0;
    const bool is_zero = waiting.keys[waiting.count - 1U].key == '0';
    if (is_command && is_zero && window->pending.count > 0) return RUN_KEY;
    bk_vim_map_found found = bk_vim_map_find(&vim->mappings, mode, &waiting);
    // A mapping may start in a turn of a macro and end in the next one.
    while (found.turns_at != BK_VIM_NOWHERE) {
        if (!bk_vim_type_turn(vim, vim->typeahead.count - 1U - found.turns_at)) return RUN_AGAIN;
        waiting = run_keys(vim);
        found = bk_vim_map_find(&vim->mappings, mode, &waiting);
    }
    // Inside of another command no more keys come.
    if (found.may_be_longer && !is_late && vim->frames_count == 0) return RUN_WAITS;
    if (found.place == BK_VIM_NOWHERE) return RUN_KEY;
    const bk_vim_mapping *mapping = &vim->mappings.all[found.place];
    const uint32_t *to = &vim->mappings.keys[mapping->to_first];
    const uint32_t *from = &vim->mappings.keys[mapping->from_first];
    const bk_vim_typed as = {.can_map = mapping->can_map};
    BK_ASSERT(found.count == mapping->from_count);
    vim->map_depth += 1;
    run_record_mapped(vim, &waiting, found.count);
    bool is_typed = false;
    for (uint32_t index = 1; index <= found.count; index += 1) {
        is_typed = is_typed || waiting.keys[waiting.count - index].is_typed;
    }
    if (is_typed) bk_vim_change_typed(window);
    vim->typeahead.count -= found.count;
    if (vim->map_depth > vim->options.map_depth_max ||
        !bk_vim_type_first(vim, to, mapping->to_count, as)) {
        vim->map_depth = 0;
        bk_vim_type_clear(vim);
        run_drop_frames(vim);
        bk_vim_fail(window, BK_VIM_TEXT("E223: Recursive mapping"), (bk_vim_text){0});
        bk_vim_ring(window);
        return RUN_ENDS;
    }
    // If the right side starts with all of the left one, its first key is not mapped again. With
    // only a part of it, as in `:nmap <leader>a <leader>b`, it is another mapping.
    uint32_t same = 0;
    while (same < mapping->from_count && same < mapping->to_count && to[same] == from[same]) {
        same += 1;
    }
    if (same == mapping->from_count) {
        vim->typeahead.keys[vim->typeahead.count - 1U].can_map = false;
    }
    return RUN_AGAIN;
}

/// Whether a CTRL-\\ waits for the next key, and is not a letter that something waits for.
static bool run_opens_slash(const bk_vim_window *window, uint32_t key) {
    const bk_vim_pending *pending = &window->pending;
    BK_ASSERT(window->buffer != NULL);
    BK_ASSERT(!window->has_slash);
    if (key != BK_VIM_CTRL('\\')) return false;
    if (window->mode == BK_VIM_COMMAND_LINE && window->line.is_confirm) return true;
    const uint32_t mode = bk_vim_run_map_mode(window);
    if (mode != 0) return !bk_vim_map_is_forgotten(&window->vim->mappings, mode, key);
    // After `r` or `f` too, but not after their CTRL-V.
    return window->mode <= BK_VIM_VISUAL_BLOCK && !pending->is_literal &&
           pending->letters_missing == 0;
}

/// The key after a CTRL-\\: with CTRL-N and CTRL-G it leaves any mode. False if it is a key as any
/// other, or the Escape that it is changed into.
static bool run_slash(bk_vim_window *window, uint32_t *key) {
    const bool leaves = *key == BK_VIM_CTRL('n') || *key == BK_VIM_CTRL('g');
    BK_ASSERT(window->has_slash);
    BK_ASSERT(window->mode <= BK_VIM_COMMAND_LINE);
    window->has_slash = false;
    if (window->mode == BK_VIM_INSERT || window->mode == BK_VIM_REPLACE) {
        if (leaves) {
            *key = BK_VIM_KEY_ESCAPE;
            window->insert.count = 1; // As Vim, which only repeats with an Escape.
        }
        if (*key != BK_VIM_CTRL('o')) return false;
        bk_vim_fail(window, BK_VIM_TEXT("CTRL-\\ CTRL-O is not here"), (bk_vim_text){0});
        return true;
    }
    if (window->mode == BK_VIM_COMMAND_LINE && window->line.is_confirm) {
        if (leaves) *key = BK_VIM_KEY_ESCAPE;
        return false;
    }
    if (window->mode == BK_VIM_COMMAND_LINE) {
        if (leaves) bk_vim_line_cancel(window);
        if (*key == 'e') {
            bk_vim_fail(window, BK_VIM_TEXT("CTRL-\\ e is not here"), (bk_vim_text){0});
        }
        return leaves || *key == 'e';
    }
    bk_vim_pending_clear(window);
    if (!leaves) return true; // Vim takes both, and an area stays.
    bk_vim_visual_close(window);
    bk_vim_insert_leave_command(window);
    BK_ASSERT(window->mode == BK_VIM_NORMAL);
    return true;
}

static bool run_dispatch(bk_vim_window *window, bk_vim_typed typed) {
    BK_ASSERT(window->buffer != NULL);
    BK_ASSERT(window->cursor <= UINT32_MAX - 1U);
    window->vim->is_key_typed = typed.is_typed;
    if (typed.key == BK_VIM_KEY_NOTHING || typed.key == BK_VIM_KEY_IGNORE) return true;
    if (typed.key == BK_VIM_KEY_INSERT_AGAIN || typed.key == BK_VIM_KEY_REPLACE_AGAIN) {
        bk_vim_insert_after_macro(window, typed.key == BK_VIM_KEY_REPLACE_AGAIN);
        return true;
    }
    if (window->has_slash) {
        if (run_slash(window, &typed.key)) return true;
    } else if (run_opens_slash(window, typed.key)) {
        window->has_slash = true;
        return true;
    }
    if (window->mode == BK_VIM_INSERT || window->mode == BK_VIM_REPLACE) {
        return bk_vim_insert_key(window, typed.key, typed.is_typed);
    }
    if (bk_vim_key_is_paste(typed.key)) return true; // Of a macro, where no insert is open now.
    if (window->mode == BK_VIM_COMMAND_LINE) {
        return bk_vim_line_key(window, typed.key, typed.is_typed);
    }
    const bool is_done = bk_vim_normal_key(window, typed.key, typed.is_typed);
    if (window->mode == BK_VIM_VISUAL_LINE) bk_vim_fold_select(window);
    return is_done;
}

void bk_vim_run_finish(bk_vim_window *window) {
    const struct blk_vim *vim = window->vim;
    uint32_t depth = 0;
    BK_ASSERT(window->buffer != NULL);
    // The question of a substitution has its own.
    if (window->mode == BK_VIM_COMMAND_LINE && window->line.is_confirm) return;
    for (uint32_t index = 0; index < vim->frames_count; index += 1) {
        if (vim->frames[index].window == window->id) depth = vim->frames[index].change_depth;
    }
    if (window->mode == BK_VIM_INSERT || window->mode == BK_VIM_REPLACE) {
        // An insert has one, which its end closes, and it has all the ones around it.
        if (window->change_depth > depth + 1U) window->change_depth = depth + 1U;
        BK_ASSERT(window->change_depth > 0);
        return;
    }
    if (window->change_depth <= depth) return;
    window->change_depth = depth + 1U;
    bk_vim_change_end(window);
    BK_ASSERT(window->change_depth == depth);
}

/// The end of a command of Normal mode, if it is one: a line or a `:g` that goes on is not at its
/// end, nor a count or a `g`, and an insert ends with its Escape. An operator that waits is.
static void run_jump_ends(bk_vim_window *window) {
    const struct blk_vim *vim = window->vim;
    const bk_vim_pending *pending = &window->pending;
    BK_ASSERT(window->buffer != NULL);
    BK_ASSERT(vim->frames_count <= BK_VIM_FRAMES_MAX);
    if (window->mode != BK_VIM_NORMAL && !bk_vim_is_visual(window->mode)) return;
    if (pending->await != BK_VIM_AWAIT_NONE || pending->prefix != 0) return;
    if (pending->count != 0 || window->has_slash) return;
    if (vim->frames_count > 0) {
        const bk_vim_frame_kind kind = vim->frames[vim->frames_count - 1U].kind;
        if (kind == BK_VIM_FRAME_LINE || kind == BK_VIM_FRAME_GLOBAL) return;
    }
    bk_vim_jump_ends(window);
}

void bk_vim_run_forget_all(struct blk_vim *vim) {
    BK_ASSERT(vim->frames_count <= BK_VIM_FRAMES_MAX);
    vim->blocked = (bk_vim_blocked){0};
    bk_vim_type_clear(vim);
    vim->keys_window = 0;
    vim->waits_mapping = false;
    // All of them are of one window: no key goes to another one meanwhile.
    bk_vim_window *window = NULL;
    if (vim->frames_count > 0) window = &vim->windows[vim->frames[0].window - 1U];
    run_drop_frames(vim);
    if (window != NULL) {
        bk_vim_run_finish(window);
        run_jump_ends(window);
    }
    BK_ASSERT(vim->typeahead.count == 0);
}

void bk_vim_run_refuse(bk_vim_window *window, const bk_vim_blocked *blocked) {
    struct blk_vim *vim = window->vim;
    BK_ASSERT(blocked->number != 0);
    BK_ASSERT(vim->blocked.number == 0);
    if (blocked->is_quiet) return;
    const uint32_t frames = vim->frames_count;
    const bool has_line = frames > 0 && vim->frames[frames - 1U].kind == BK_VIM_FRAME_LINE;
    if (blocked->is_line && has_line) bk_vim_frame_drop(vim);
    uint32_t around = vim->frames_count;
    while (around > 0 && vim->frames[around - 1U].kind == BK_VIM_FRAME_LINE) around -= 1;
    if (blocked->is_line && around > 0 && vim->frames[around - 1U].kind == BK_VIM_FRAME_GLOBAL) {
        while (vim->frames_count > around) bk_vim_frame_drop(vim);
        vim->frames[around - 1U].has_failed = true;
    }
    window->is_failed = true;
    bk_vim_run_abort(window);
    bk_vim_run_finish(window);
    run_jump_ends(window);
}

void bk_vim_run_to_normal(bk_vim_window *window) {
    BK_ASSERT(window->buffer != NULL);
    if (window->mode == BK_VIM_COMMAND_LINE) bk_vim_line_cancel(window);
    if (window->mode == BK_VIM_INSERT || window->mode == BK_VIM_REPLACE) {
        bk_vim_insert_leave(window);
    }
    window->insert.one_command = 0;
    window->held.is_held = false;
    window->has_slash = false;
    bk_vim_visual_close(window);
    bk_vim_pending_clear(window);
    bk_vim_run_finish(window); // The line that a question was of is still open.
    BK_ASSERT(window->mode == BK_VIM_NORMAL);
}

/// What is left of a line, of a `:normal` or of a `:g` is of the window where it goes on.
static void run_frames_go(bk_vim_window *window, bk_vim_window *next) {
    struct blk_vim *vim = window->vim;
    BK_ASSERT(vim->frames_count <= BK_VIM_FRAMES_MAX);
    for (uint32_t index = 0; index < vim->frames_count; index += 1) {
        bk_vim_frame *frame = &vim->frames[index];
        BK_ASSERT(frame->window == window->id);
        BK_ASSERT(frame->kind != BK_VIM_FRAME_REPEAT); // It writes, and asks the app for nothing.
        frame->window = next->id;
        bk_vim_change_begin(next);
        frame->change_depth = next->change_depth;
        // Nothing was typed there, so undo goes to where its first edit is, as after an undo.
        next->change_is_undone = true;
        if (frame->lines == NULL || next->buffer == window->buffer) continue;
        // Its lines were of the other text. As in Vim, no line of this one has the pattern.
        frame->line_at = 0;
        frame->lines_count = 0;
        frame->is_lost = false;
    }
}

void bk_vim_run_go(bk_vim_window *window, bk_vim_window *next) {
    struct blk_vim *vim = window->vim;
    BK_ASSERT(window != next);
    BK_ASSERT(vim->blocked.number == 0);
    bk_vim_follow(next, (bk_vim_told){0}); // The app may have put the cursor in some place.
    bk_vim_run_to_normal(next);            // Somebody may have left it in the middle of something.
    // Vim ends the step of a text when it leaves it, and nothing was typed there since (#829).
    bk_vim_change_again(next);
    run_frames_go(window, next);
    bk_vim_insert_go(window, next);
    bk_vim_run_to_normal(window);
    bk_vim_jump_ends(window);
    vim->keys_window = next->id;
    BK_ASSERT(window->change_depth == 0);
}

void bk_vim_run_forget_asked(bk_vim_window *window) {
    struct blk_vim *vim = window->vim;
    bk_vim_blocked *blocked = &vim->blocked;
    BK_ASSERT(blocked->window == 0 || blocked->window <= vim->windows_max);
    if (blocked->number == 0 || blocked->window != window->id) return;
    if (blocked->keys_again == 0) return;
    BK_ASSERT(blocked->keys_again <= vim->typeahead.count);
    vim->typeahead.count -= blocked->keys_again;
    blocked->keys_again = 0;
    window->insert.paste = BK_VIM_PASTE_NONE;
    window->line.paste = BK_VIM_PASTE_NONE;
}

void bk_vim_run_forget_repeat(bk_vim_window *window, bool ends) {
    struct blk_vim *vim = window->vim;
    BK_ASSERT(vim->frames_count <= BK_VIM_FRAMES_MAX);
    if (!ends || window->insert.is_repeating) bk_vim_run_forget_asked(window);
    if (!window->insert.is_repeating) return;
    // Nothing is done inside of a repetition that has a frame, so it is the last one.
    BK_ASSERT(vim->frames_count > 0);
    bk_vim_frame *frame = &vim->frames[vim->frames_count - 1U];
    BK_ASSERT(frame->kind == BK_VIM_FRAME_REPEAT);
    BK_ASSERT(frame->window == window->id);
    if (ends) {
        frame->lines_count = 0;
        return;
    }
    BK_SEEN(VIM_REPEAT_LEFT);
    vim->frames_count -= 1;
    window->insert.is_repeating = false;
}

void bk_vim_run_forget_question(bk_vim_window *window) {
    struct blk_vim *vim = window->vim;
    BK_ASSERT(vim->frames_count <= BK_VIM_FRAMES_MAX);
    if (window->mode != BK_VIM_COMMAND_LINE || !window->line.is_confirm) return;
    while (vim->frames_count > 0 && vim->frames[vim->frames_count - 1U].window == window->id) {
        bk_vim_frame_drop(vim);
    }
    window->held.is_held = false; // Its command never ends. A later one would do the operator.
    // With nothing left to do here, the keys may be of another window.
    const bool is_free = vim->frames_count == 0 && vim->typeahead.count == 0;
    if (is_free && vim->keys_window == window->id) vim->keys_window = 0;
    bk_vim_confirm_end(window);
    bk_vim_run_finish(window);
    run_jump_ends(window);
    BK_ASSERT(window->mode == BK_VIM_NORMAL);
}

/// Whether a `:g`, or what is left of a line, waits for the answer to a question, which comes from
/// the keys that are typed.
static bool run_asks(const struct blk_vim *vim, const bk_vim_window *window) {
    BK_ASSERT(vim->frames_count > 0);
    BK_ASSERT(window->buffer != NULL);
    const bk_vim_frame_kind kind = vim->frames[vim->frames_count - 1U].kind;
    if (kind != BK_VIM_FRAME_GLOBAL && kind != BK_VIM_FRAME_LINE) return false;
    return window->mode == BK_VIM_COMMAND_LINE && window->line.is_confirm;
}

/// The document has no room, and all is as it was before the unit.
static void run_waits(struct blk_vim *vim) {
    BK_ASSERT(vim->blocked.number != 0 || vim->scratch.is_full);
    bk_vim_scratch_return(&vim->scratch, run_scratch_kept(vim));
    BK_ASSERT(vim->scratch.used <= vim->scratch.size);
}

/// Takes the next key and does it.
static void run_key(bk_vim_window *window) {
    struct blk_vim *vim = window->vim;
    bk_vim_pairs_hear(window);
    bk_vim_places_command(window);
    bk_vim_typed typed = bk_vim_type_take(vim);
    if (typed.is_typed && !typed.is_again) bk_vim_change_typed(window);
    bk_vim_room_open(window, &typed); // If it has to wait, it is this same key again.
    if (typed.is_typed && !typed.is_again) typed.key = bk_vim_side_key(window, typed.key);
    // An answer to a `:g` is one of the keys that come after it.
    for (uint32_t index = 0; index < vim->frames_count; index += 1) {
        uint32_t *below = &vim->frames[index].keys_below;
        if (*below > vim->typeahead.count) *below = vim->typeahead.count;
    }
    vim->map_depth = 0;
    const bool is_recorded = typed.is_typed && !typed.is_again && vim->recording != 0;
    if (is_recorded) bk_vim_record_key(&vim->recorded, typed.key);
    if (is_recorded) vim->recorded_last += 1;
    window->is_unhandled = false;
    const uint32_t frames = vim->frames_count;
    bk_vim_area_key(window, typed.key);
    bool is_done = run_dispatch(window, typed);
    bk_vim_follow_places(window);
    if (bk_vim_room_close(window)) {
        run_waits(vim);
        return;
    }
    const bool is_refused = bk_vim_room_refused(window);
    if (is_refused) is_done = false;
    vim->recorded_last = 0;
    bk_vim_area_done(window, is_done);
    if (!is_done) bk_vim_run_abort(window);
    // An insert may be the last thing of a line that opened a change of its own.
    bk_vim_run_finish(window);
    if (vim->frames_count <= frames) run_jump_ends(window); // Or it goes on in the one that it put.
    if (is_recorded && window->is_unhandled && vim->recorded.count > 0) vim->recorded.count -= 1;
    bk_vim_insert_after_command(window);
    const bool is_complete = window->pending.keys_count == 0 &&
                             window->pending.op == BK_VIM_OP_NONE;
    if (window->mode != BK_VIM_COMMAND_LINE && is_complete) {
        bk_vim_screen_follow_key(window, typed.is_typed);
    }
    if (vim->scratch.is_full || is_refused) bk_vim_room_go_back(window);
    if (vim->scratch.is_full) return;
    bk_vim_scratch_return(&vim->scratch, run_scratch_kept(vim));
    BK_ASSERT(vim->scratch.used <= vim->scratch.size);
}

/// There was no room for something: the command ends there, and so do the ones around it.
static void run_stop(struct blk_vim *vim, bk_vim_window *window) {
    BK_ASSERT(vim->scratch.is_full);
    const bool inserts = window->mode == BK_VIM_INSERT || window->mode == BK_VIM_REPLACE;
    const bool is_inside = vim->frames_count > 0;
    bk_vim_type_clear(vim);
    run_drop_frames(vim);
    if (inserts && is_inside) { // The one of a `:normal` ends with it, and nobody types there.
        (void)bk_vim_insert_close(window);
        vim->scratch.is_full = true; // It is why the command failed.
    }
    if (window->mode == BK_VIM_COMMAND_LINE && window->line.is_confirm) bk_vim_confirm_end(window);
    bk_vim_pending_clear(window);
    bk_vim_area_fails(window);
    bk_vim_run_finish(window);
    run_jump_ends(window);
    BK_ASSERT(vim->typeahead.count == 0);
}

/// A command of a `:g` failed, so it ends too. It may be of another one inside, which is a line.
/// The cursor goes to the first letter of its line if a `:s` changed something, as at its end.
static void run_drop_global(struct blk_vim *vim) {
    uint32_t count = vim->frames_count;
    BK_ASSERT(count < BK_VIM_FRAMES_MAX);
    while (count > 0 && vim->frames[count - 1U].kind == BK_VIM_FRAME_LINE) count -= 1;
    if (count == 0 || vim->frames[count - 1U].kind != BK_VIM_FRAME_GLOBAL) return;
    const bk_vim_frame *frame = &vim->frames[count - 1U];
    bk_vim_window *window = &vim->windows[frame->window - 1U];
    if (frame->has_replaced) {
        bk_vim_ex_go(window, bk_vim_place_of(window, window->cursor).row);
    }
    vim->frames_count = count - 1U;
    BK_ASSERT(vim->frames_count < BK_VIM_FRAMES_MAX);
}

/// Goes on with the last frame, as a line or a `:g`, if its keys are done. False if there are keys
/// to do.
static bool run_frame(struct blk_vim *vim) {
    if (vim->frames_count == 0) return false;
    bk_vim_frame *frame = &vim->frames[vim->frames_count - 1U];
    BK_ASSERT(frame->keys_below <= vim->typeahead.count);
    if (vim->typeahead.count > frame->keys_below) return false;
    bk_vim_window *window = &vim->windows[frame->window - 1U];
    if (run_asks(vim, window)) return false;
    bk_vim_scratch_return(&vim->scratch, frame->scratch_used);
    bk_vim_pairs_hear(window);
    bk_vim_places_command(window);
    bk_vim_room_open(window, NULL);
    const bk_vim_progress step = bk_vim_ex_step(vim, frame);
    const bk_vim_frame_kind kind = frame->kind;
    // One that ended put no other over it.
    if (step != BK_VIM_STEP_AGAIN && vim->frames_count > 0) bk_vim_frame_drop(vim);
    if (step == BK_VIM_STEP_FAILS && kind == BK_VIM_FRAME_LINE) run_drop_global(vim);
    const bk_vim_held *held = &window->held;
    bool is_done = step != BK_VIM_STEP_FAILS;
    if (step == BK_VIM_STEP_ENDS && held->is_held && vim->frames_count <= held->frames) {
        is_done = bk_vim_line_held(window);
    }
    if (bk_vim_room_close(window)) {
        run_waits(vim);
        return true;
    }
    const bool is_refused = bk_vim_room_refused(window);
    if (is_refused) is_done = false;
    if (!is_done) {
        window->is_failed = true;
        bk_vim_run_abort(window);
    }
    bk_vim_run_finish(window);
    if (step != BK_VIM_STEP_AGAIN) run_jump_ends(window);
    // A CTRL-O at the end of a line of a `:normal` waits for the first command of the next one.
    const bool has_keys = kind == BK_VIM_FRAME_NORMAL && step == BK_VIM_STEP_AGAIN;
    if (window->insert.one_command == 2 && !has_keys) bk_vim_insert_after_command(window);
    if (step == BK_VIM_STEP_ENDS && kind == BK_VIM_FRAME_REPEAT) {
        bk_vim_screen_follow_key(window, false);
    }
    if (vim->scratch.is_full || is_refused) bk_vim_room_go_back(window);
    BK_ASSERT(vim->frames_count <= BK_VIM_FRAMES_MAX);
    return true;
}

void bk_vim_run(struct blk_vim *vim, bool is_late) {
    bool is_waiting = !is_late;
    vim->waits_mapping = false;
    while (vim->blocked.number == 0 && vim->keys_window != 0) {
        bk_vim_window *window = &vim->windows[vim->keys_window - 1U];
        BK_ASSERT(window->buffer != NULL);
        if (vim->scratch.is_full) {
            run_stop(vim, window);
            break;
        }
        if (run_frame(vim)) continue;
        if (vim->typeahead.count == 0) break;
        if (vim->typeahead.keys[vim->typeahead.count - 1U].is_turns) {
            (void)bk_vim_type_turn(vim, vim->typeahead.count - 1U);
            continue;
        }
        if (!bk_vim_run_spend(window)) {
            bk_vim_run_abort(window);
            const bool inserts = window->mode == BK_VIM_INSERT || window->mode == BK_VIM_REPLACE;
            if (inserts) bk_vim_insert_leave(window);
            bk_vim_run_finish(window);
            break;
        }
        const run_mapped mapped = run_map(window, !is_waiting);
        if (mapped == RUN_WAITS) {
            vim->waits_mapping = true;
            return;
        }
        if (mapped == RUN_ENDS) {
            bk_vim_run_finish(window);
            break;
        }
        if (mapped == RUN_AGAIN) {
            is_waiting = true;
            continue;
        }
        run_key(window);
    }
    if (vim->typeahead.count == 0 && vim->frames_count == 0) vim->keys_window = 0;
    BK_ASSERT(!vim->waits_mapping);
}

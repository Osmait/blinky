// `:g`, `:v` and `:normal`: a command, or some keys, for some lines. Each one leaves a frame, and
// the loop of the keys comes back for the next line when the keys of the last one are done.
#define BLK_UNSTABLE
#include "base/assert.h"
#include "base/seen.h"

#include "vim/edits.h"
#include "vim/events.h"
#include "vim/ex.h"
#include "vim/ex_parts.h"
#include "vim/insert.h"
#include "vim/jumps.h"
#include "vim/kept.h"
#include "vim/letters.h"
#include "vim/line.h"
#include "vim/lines.h"
#include "vim/matches.h"
#include "vim/notation.h"
#include "vim/operators.h"
#include "vim/pending.h"
#include "vim/scratch.h"
#include "vim/search.h"
#include "vim/structs.h"
#include "vim/typeahead.h"

#include <stdbool.h>
#include <stddef.h>
#include <stdint.h>

#define LINES_FIRST 64U

bool bk_vim_ex_in_global(const bk_vim_window *window) {
    const struct blk_vim *vim = window->vim;
    BK_ASSERT(window->id > 0);
    BK_ASSERT(vim->frames_count <= BK_VIM_FRAMES_MAX);
    for (uint32_t index = 0; index < vim->frames_count; index += 1) {
        if (vim->frames[index].kind == BK_VIM_FRAME_GLOBAL) return true;
    }
    return false;
}

void bk_vim_ex_global_replaced(bk_vim_window *window) {
    struct blk_vim *vim = window->vim;
    BK_ASSERT(window->id > 0);
    BK_ASSERT(vim->frames_count <= BK_VIM_FRAMES_MAX);
    for (uint32_t index = 0; index < vim->frames_count; index += 1) {
        if (vim->frames[index].kind == BK_VIM_FRAME_GLOBAL) vim->frames[index].has_replaced = true;
    }
}

bool bk_vim_ex_keeps_end(const bk_vim_window *window) {
    const struct blk_vim *vim = window->vim;
    BK_ASSERT(window->id > 0);
    BK_ASSERT(vim->frames_count <= BK_VIM_FRAMES_MAX);
    for (uint32_t index = 0; index < vim->frames_count; index += 1) {
        const bk_vim_frame *frame = &vim->frames[index];
        if (frame->keeps_end && frame->window == window->id) return true;
    }
    return false;
}

void bk_vim_ex_say(bk_vim_window *window, bk_vim_text text) {
    struct blk_vim *vim = window->vim;
    BK_ASSERT(vim->frames_count <= BK_VIM_FRAMES_MAX);
    BK_ASSERT(text.bytes != NULL || text.size == 0);
    // The command may be one of several between `|`.
    uint32_t place = vim->frames_count;
    while (place > 0 && vim->frames[place - 1U].kind == BK_VIM_FRAME_LINE) place -= 1;
    if (place == 0 || vim->frames[place - 1U].kind != BK_VIM_FRAME_GLOBAL) {
        bk_vim_say(window, BK_VIM_SAYS, text);
        return;
    }
    bk_vim_frame *frame = &vim->frames[place - 1U];
    if (frame->output.size > 0) (void)bk_vim_kept_add(&frame->output, BK_VIM_TEXT("\n"));
    const uint32_t left = frame->output.room - frame->output.size;
    (void)bk_vim_kept_add(&frame->output, bk_vim_text_part(text, 0, left));
}

/// Some rows, as the bytes where they start.
typedef struct global_lines {
    uint32_t *all;
    uint32_t count;
    uint32_t room;
} global_lines;

static void global_add(bk_vim_window *window, global_lines *lines, uint32_t row) {
    BK_ASSERT(row <= bk_vim_row_last(window));
    BK_ASSERT(lines->count <= lines->room);
    if (lines->count == lines->room) {
        const uint32_t room = lines->room == 0 ? LINES_FIRST : lines->room * 2U;
        uint32_t *all = bk_vim_scratch_grow(&window->vim->scratch, lines->all,
            lines->room * (uint32_t)sizeof(uint32_t), (uint64_t)room * sizeof(uint32_t));
        if (all == NULL) return;
        lines->all = all;
        lines->room = room;
    }
    lines->all[lines->count] = bk_vim_line_start(window, row);
    lines->count += 1;
}

bool bk_vim_frame_push(bk_vim_window *window, bk_vim_frame *frame) {
    struct blk_vim *vim = window->vim;
    BK_ASSERT(vim->frames_count <= BK_VIM_FRAMES_MAX);
    if (vim->scratch.is_full) return false;
    if (vim->frames_count == BK_VIM_FRAMES_MAX) {
        bk_vim_fail(
            window, BK_VIM_TEXT("E192: Recursive use of :normal too deep"), (bk_vim_text){0});
        return false;
    }
    frame->window = window->id;
    frame->keys_below = vim->typeahead.count;
    frame->scratch_used = vim->scratch.used;
    frame->change_depth = window->change_depth;
    frame->is_quiet = bk_vim_type_is_quiet(vim);
    vim->frames[vim->frames_count] = *frame;
    vim->frames_count += 1;
    vim->keys_window = window->id;
    if (frame->kind == BK_VIM_FRAME_NORMAL) {
        bk_vim_insert_command_leave(window, &vim->frames[vim->frames_count - 1U]);
    }
    BK_ASSERT(vim->frames_count <= BK_VIM_FRAMES_MAX);
    return true;
}

void bk_vim_frame_drop(struct blk_vim *vim) {
    BK_ASSERT(vim->frames_count > 0);
    BK_ASSERT(vim->frames_count <= BK_VIM_FRAMES_MAX);
    vim->frames_count -= 1;
    const bk_vim_frame *frame = &vim->frames[vim->frames_count];
    if (frame->ends_command) bk_vim_ex_ended(vim);
    if (frame->kind != BK_VIM_FRAME_NORMAL) return;
    bk_vim_insert_command_back(&vim->windows[frame->window - 1U], frame);
}

/// A command that goes line by line. All of it is one change.
static bool global_open(bk_vim_window *window, bk_vim_frame *frame) {
    struct blk_vim *vim = window->vim;
    BK_ASSERT(frame->line_at <= frame->lines_count);
    frame->origin = window->cursor;
    if (!bk_vim_frame_push(window, frame)) return false;
    bk_vim_change_begin(window);
    vim->frames[vim->frames_count - 1U].change_depth = window->change_depth;
    BK_ASSERT(window->change_depth > 0);
    return true;
}

/// The rows of a range that have the pattern that is ready, or the ones that do not. False, with a
/// message, if the pattern takes too long: no line may be done then.
static bool global_find(
    bk_vim_window *window, const bk_vim_ex_range *range, bool is_without, global_lines *lines) {
    uint32_t next = range->first; // The first row that nobody has looked at.
    BK_ASSERT(range->first <= range->last);
    BK_ASSERT(range->last <= bk_vim_row_last(window));
    while (next <= range->last && !window->vim->scratch.is_full) {
        bk_vim_match match = {0};
        uint32_t row = range->last + 1U;
        const bk_vim_found found = bk_vim_match_next(
            window, bk_vim_line_start(window, next), &match);
        if (found == BK_VIM_FOUND_SLOW) return bk_vim_match_slow(window);
        if (found == BK_VIM_FOUND_ONE) {
            const uint32_t at = bk_vim_place_of(window, match.start).row;
            if (at < row) row = at;
        }
        // A match may start before the place where its text does, with a `\zs`.
        if (row < next) row = next;
        for (; next < row; next += 1) {
            if (is_without) global_add(window, lines, next);
        }
        if (row <= range->last && !is_without) global_add(window, lines, row);
        next = row + 1U;
    }
    return !window->vim->scratch.is_full;
}

/// Reads the pattern, which is the last one from now on, and makes it ready for a range. `rest` is
/// the command after it. False, with a message, if it makes no sense.
static bool global_pattern(
    bk_vim_window *window, bk_vim_text argument, bool keeps_end, bk_vim_text *rest) {
    struct blk_vim *vim = window->vim;
    const uint8_t sign = argument.bytes[0];
    uint32_t at = 0;
    BK_ASSERT(argument.size > 0);
    if (bk_vim_is_alpha(sign) || sign >= 0x80U) { // The first byte of a letter is not one.
        bk_vim_fail(window, BK_VIM_TEXT("E146: Regular expressions can't be delimited by letters"),
            (bk_vim_text){0});
        return false;
    }
    bk_vim_text last = bk_vim_kept_text(&vim->search.pattern);
    bk_vim_text written = {0};
    if (sign == '\\') { // `:g\\/` and `:g\\&` have the pattern of before.
        if (!bk_vim_ex_pattern_last(window, argument.size > 1U ? argument.bytes[1] : 0, &last)) {
            return false;
        }
        at = 2;
    } else {
        written = bk_vim_ex_pattern(window, argument, &at);
    }
    bk_vim_build build = bk_vim_build_open(&vim->scratch);
    for (uint32_t index = 0; index < written.size; index += 1) {
        if (written.bytes[index] == '\\' && index + 1U < written.size) {
            if (written.bytes[index + 1U] != sign) bk_vim_build_fill(&build, '\\', 1);
            index += 1;
        }
        bk_vim_build_fill(&build, written.bytes[index], 1);
    }
    const bk_vim_text pattern = build.size > 0 ? bk_vim_build_text(&build) : last;
    if (pattern.size == 0) {
        bk_vim_fail(window, BK_VIM_TEXT("E35: No previous regular expression"), (bk_vim_text){0});
        return false;
    }
    if (!bk_vim_search_keep(window, pattern, vim->search.is_forward)) return false;
    const bk_vim_text kept = bk_vim_kept_text(&vim->search.pattern);
    if (!bk_vim_kept_set(&vim->search.sub_pattern, kept)) return false; // `:&` looks for it too.
    if (!bk_vim_match_set_range(window, kept, BK_VIM_CASE_USUAL, keeps_end)) return false;
    // The blanks at its end may be keys, as in `:g/x/normal I# `.
    *rest = bk_vim_text_trim_start(bk_vim_text_part(argument, at, argument.size));
    if (rest->size == 0) *rest = BK_VIM_TEXT("p");
    BK_ASSERT(kept.size > 0);
    return true;
}

bool bk_vim_ex_global(bk_vim_window *window, const bk_vim_ex_command *command) {
    struct blk_vim *vim = window->vim;
    const bool is_without = command->has_bang || command->name.bytes[0] == 'v';
    const bool is_inside = bk_vim_ex_in_global(window);
    bk_vim_ex_range range = command->range;
    BK_ASSERT(command->id == BK_VIM_EX_GLOBAL);
    if (command->argument.size == 0) {
        bk_vim_fail(
            window, BK_VIM_TEXT("E148: Regular expression missing from :global"), (bk_vim_text){0});
        return false;
    }
    const bool is_all = range.first == 0 && range.last >= bk_vim_row_last_written(window);
    if (is_inside && !is_all) { // As without a range.
        bk_vim_fail(window, BK_VIM_TEXT("E147: Cannot do :global recursive with a range"),
            (bk_vim_text){0});
        return false;
    }
    if (is_inside) {
        range.first = bk_vim_place_of(window, window->cursor).row;
        range.last = range.first;
    }
    bk_vim_text rest = {0};
    const bool keeps_end = bk_vim_ex_leaves_end(window, &range);
    if (!global_pattern(window, command->argument, keeps_end, &rest)) return false;
    // As Vim: after two ranges it does nothing, but its pattern is the last one.
    if (command->has_skipped) return true;
    global_lines lines = {0};
    if (!global_find(window, &range, is_without, &lines)) return false;
    // Inside of another one it is for the line of that one, and what it says is of that one too.
    if (is_inside) return lines.count == 0 || bk_vim_ex_open(window, rest);
    if (lines.count == 0) {
        bk_vim_build says = bk_vim_build_open(&vim->scratch);
        bk_vim_build_add(&says, BK_VIM_TEXT("Pattern not found: "));
        bk_vim_build_add(&says, bk_vim_kept_text(&vim->search.pattern));
        bk_vim_say(window, BK_VIM_SAYS, bk_vim_build_text(&says));
        return true;
    }
    uint8_t *output = bk_vim_scratch_take(&vim->scratch, BK_VIM_LINE_BYTES);
    if (output == NULL) return false;
    bk_vim_frame frame = {.kind = BK_VIM_FRAME_GLOBAL,
        .command = rest,
        .lines = lines.all,
        .lines_count = lines.count,
        .keeps_end = keeps_end,
        .output = {.bytes = output, .room = BK_VIM_LINE_BYTES}};
    BK_ASSERT(!is_inside);
    bk_vim_jump_add(window, window->cursor);
    return global_open(window, &frame);
}

bool bk_vim_ex_normal(bk_vim_window *window, const bk_vim_ex_command *command) {
    const bk_vim_text text = bk_vim_text_trim_start(command->argument);
    const bk_vim_ex_range *range = &command->range;
    BK_ASSERT(command->id == BK_VIM_EX_NORMAL);
    BK_ASSERT(range->last <= bk_vim_row_last(window));
    if (text.size == 0) return true;
    // The keys are as they are, without the names between `<` and `>`.
    bk_vim_keys keys = bk_vim_keys_open(&window->vim->scratch);
    bk_vim_raw_read(text, &keys);
    const bool has_rows = range->given > 0;
    bk_vim_frame frame = {.kind = BK_VIM_FRAME_NORMAL,
        .keys = keys.all,
        .keys_count = keys.count,
        .line_at = has_rows ? range->first : 0U,
        .lines_count = has_rows ? range->last + 1U : 0U,
        .has_rows = has_rows,
        .keeps_end = has_rows && bk_vim_ex_leaves_end(window, range),
        .can_map = !command->has_bang};
    return global_open(window, &frame);
}

bool bk_vim_ex_type_keys(bk_vim_window *window, const bk_vim_keys *keys) {
    bk_vim_frame frame = {
        .kind = BK_VIM_FRAME_NORMAL, .keys = keys->all, .keys_count = keys->count};
    BK_ASSERT(keys->count > 0);
    BK_ASSERT(window->mode == BK_VIM_NORMAL);
    return global_open(window, &frame);
}

/// The keys of a line are done, and whatever they left open ends, as if Escape was typed.
static void global_end_line(bk_vim_window *window) {
    BK_ASSERT(window->buffer != NULL);
    BK_ASSERT(window->mode <= BK_VIM_COMMAND_LINE);
    if (window->mode == BK_VIM_INSERT || window->mode == BK_VIM_REPLACE) {
        (void)bk_vim_insert_close(window);
    }
    if (window->mode == BK_VIM_COMMAND_LINE) bk_vim_line_cancel(window);
    bk_vim_pending_clear(window);
}

/// More lines at once gain little, and what they need of the scratch is this small.
#define LINES_AT_ONCE 1024U
#define LINE_AT_ONCE_BYTES 512U

uint32_t bk_vim_ex_lines_at_once(const bk_vim_window *window, const bk_vim_frame *frame) {
    const bk_vim_scratch *scratch = &window->vim->scratch;
    BK_ASSERT(frame->line_at < frame->lines_count);
    BK_ASSERT(scratch->used <= scratch->size);
    const uint32_t left = frame->lines_count - frame->line_at;
    const uint32_t fit = (scratch->size - scratch->used) / LINE_AT_ONCE_BYTES;
    const uint32_t most = fit < LINES_AT_ONCE ? fit : LINES_AT_ONCE;
    const uint32_t count = most < left ? most : left;
    return count > 0 ? count : 1U;
}

uint32_t bk_vim_ex_global_line(const bk_vim_frame *frame, uint32_t index) {
    BK_ASSERT(index < frame->lines_count);
    const int64_t place = (int64_t)frame->lines[index] + frame->moved;
    BK_ASSERT(place >= 0);
    BK_ASSERT(place < (int64_t)BK_VIM_NOWHERE);
    return (uint32_t)place;
}

/// The cursor goes to the start of the next line.
static void global_next_line(bk_vim_window *window, bk_vim_frame *frame) {
    const uint32_t size = bk_vim_size(window);
    BK_ASSERT(frame->lines != NULL);
    BK_ASSERT(frame->line_at < frame->lines_count);
    const int64_t place = (int64_t)frame->lines[frame->line_at] + frame->moved;
    BK_ASSERT(place >= 0);
    const uint32_t inside = place < (int64_t)size ? (uint32_t)place : size;
    window->cursor = bk_vim_line_start(window, bk_vim_place_of(window, inside).row);
    frame->line_at += 1;
}

/// The cursor goes to the start of the next row, or of the last one if there are not so many left.
static void global_next_row(bk_vim_window *window, bk_vim_frame *frame) {
    const uint32_t last = frame->keeps_end ? bk_vim_row_last_written(window)
                                           : bk_vim_row_last(window);
    BK_ASSERT(frame->has_rows);
    BK_ASSERT(frame->line_at < frame->lines_count);
    window->cursor = bk_vim_line_start(window, frame->line_at < last ? frame->line_at : last);
    frame->line_at += 1;
}

/// What the app writes at once. In Replace mode it goes letter by letter, for each one takes the
/// place of another.
static bk_vim_progress global_text(bk_vim_window *window, bk_vim_frame *frame) {
    const bk_vim_text text = frame->command;
    BK_ASSERT(frame->kind == BK_VIM_FRAME_TEXT);
    BK_ASSERT(window->buffer != NULL);
    const bool inserts = window->mode == BK_VIM_INSERT || window->mode == BK_VIM_REPLACE;
    if (text.size == 0 || !inserts) return BK_VIM_STEP_ENDS;
    const uint32_t size = window->mode == BK_VIM_INSERT ? text.size : bk_vim_step_after(text, 0);
    frame->command = bk_vim_text_part(text, size, text.size);
    const bool is_done = bk_vim_insert_text(window, bk_vim_text_part(text, 0, size));
    return is_done ? BK_VIM_STEP_AGAIN : BK_VIM_STEP_FAILS;
}

/// The app changed the text more than once while a line waited for it, and the others may be
/// anywhere.
static bk_vim_progress global_lost(bk_vim_window *window, bk_vim_frame *frame) {
    BK_SEEN(VIM_LINES_LOST);
    BK_ASSERT(frame->is_lost);
    BK_ASSERT(frame->lines != NULL);
    BK_ASSERT(frame->kind == BK_VIM_FRAME_GLOBAL);
    bk_vim_fail(
        window, BK_VIM_TEXT("The app changed the text, and the command stopped"), (bk_vim_text){0});
    return BK_VIM_STEP_FAILS;
}

/// Where a `:g` whose `:s` changed something ends, also if its last one failed.
static void global_first_letter(bk_vim_window *window) {
    BK_ASSERT(window->buffer != NULL);
    BK_ASSERT(window->cursor <= bk_vim_size(window));
    bk_vim_ex_go(window, bk_vim_place_of(window, window->cursor).row);
}

bk_vim_progress bk_vim_ex_step(struct blk_vim *vim, bk_vim_frame *frame) {
    bk_vim_window *window = &vim->windows[frame->window - 1U];
    if (frame->kind == BK_VIM_FRAME_LINE) return bk_vim_ex_next(window, frame);
    if (frame->kind == BK_VIM_FRAME_TEXT) return global_text(window, frame);
    if (frame->kind == BK_VIM_FRAME_REPEAT) return bk_vim_insert_again(window, frame);
    BK_ASSERT(vim->frames_count > 0);
    BK_ASSERT(frame->line_at <= frame->lines_count);
    const bool has_lines = frame->lines != NULL || frame->has_rows;
    const bool is_last = has_lines ? frame->line_at == frame->lines_count : frame->has_started;
    if (frame->is_lost && !is_last) return global_lost(window, frame);
    if (frame->kind == BK_VIM_FRAME_NORMAL) {
        if (frame->has_started) global_end_line(window);
        if (is_last) {
            // The next `j` wants the column of here, also if a `:g` takes the cursor to another
            // line.
            (void)bk_vim_want(window);
            return BK_VIM_STEP_ENDS;
        }
        frame->has_started = true;
        if (frame->has_rows) global_next_row(window, frame); // An area of the last one goes on.
        const bool is_typed = bk_vim_stuff(vim, frame->keys, frame->keys_count, frame->can_map);
        return is_typed ? BK_VIM_STEP_AGAIN : BK_VIM_STEP_FAILS;
    }
    if (frame->has_failed) {
        if (frame->has_replaced) global_first_letter(window);
        return BK_VIM_STEP_ENDS; // The error was of the keys inside, and the ones around go on.
    }
    if (is_last) {
        if (frame->has_replaced) global_first_letter(window);
        const bk_vim_text output = bk_vim_kept_text(&frame->output);
        if (output.size > 0) bk_vim_say(window, BK_VIM_SAYS, output);
        return BK_VIM_STEP_ENDS;
    }
    if (!frame->has_started) frame->goes_at_once = bk_vim_ex_goes_at_once(window, frame->command);
    frame->has_started = true;
    // A text without letters has cases of its own.
    if (frame->goes_at_once && bk_vim_size(window) > 0) {
        return bk_vim_ex_do_at_once(window, frame) ? BK_VIM_STEP_AGAIN : BK_VIM_STEP_FAILS;
    }
    global_next_line(window, frame);
    if (bk_vim_ex_run(window, frame->command)) return BK_VIM_STEP_AGAIN;
    // It ends here, as `run_drop_global` ends one whose command has several parts.
    if (frame->has_replaced) global_first_letter(window);
    return BK_VIM_STEP_FAILS;
}

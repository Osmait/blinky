#define BLK_UNSTABLE
#include "vim/area_keys.h"

#include "base/assert.h"
#include "base/seen.h"

#include "vim/key.h"
#include "vim/letters.h"
#include "vim/normal.h"
#include "vim/notation.h"
#include "vim/scratch.h"
#include "vim/structs.h"
#include "vim/typeahead.h"
#include "vim/visual.h"

#include <stdbool.h>
#include <stddef.h>
#include <stdint.h>

static bool area_line_ends(uint32_t key) {
    return key == BK_VIM_KEY_ENTER || key == BK_VIM_CTRL('m') || key == BK_VIM_CTRL('j');
}

/// A key of the line of `/` or `:`. Only what the line has at its end counts, for it may have been
/// corrected, or taken from the history.
static void area_line_key(bk_vim_window *window, uint32_t key) {
    bk_vim_area_keys *area = &window->vim->area_keys;
    BK_ASSERT(window->mode == BK_VIM_COMMAND_LINE);
    BK_ASSERT(area->record.count >= area->kept);
    const bk_vim_command_line *typed = &window->line;
    const bool is_free = !typed->is_literal && typed->paste == BK_VIM_PASTE_NONE;
    area->is_line = true;
    area->is_line_done = is_free && !typed->is_confirm && area_line_ends(key);
    if (!area->is_line_done || area->is_lost) return;
    // A `:` may leave an area, as `:normal! wv`. A `/` only makes one larger.
    if (typed->kind != ':' && !bk_vim_is_visual(window->line_mode)) return;
    if (typed->kind == ':' && area->kept == area->line) {
        // Without its count, whose range is in the line. The one of a `.` goes before all of it.
        area->record.count = area->kept;
        bk_vim_record_key(&area->record, ':');
    } else if (typed->kind == ':') { // It writes the range of the area again.
        bk_vim_record_key(&area->record, BK_VIM_CTRL('u'));
    }
    const bk_vim_text line = {.bytes = window->line.text.bytes, .size = window->line.text.size};
    bk_vim_record_line(&area->record, line);
}

/// Whether the keys of a line go on, as the ones of a `:normal`.
static bool area_is_inside(const bk_vim_window *window) {
    const bk_vim_area_keys *area = &window->vim->area_keys;
    BK_ASSERT(area->line <= area->kept);
    BK_ASSERT(area->has_line || area->line == 0);
    return area->has_line && window->vim->frames_count > 0;
}

/// Leaves only the keys up to the end of the line, or none.
static void area_to_line(bk_vim_area_keys *area) {
    BK_ASSERT(area->line <= area->record.count);
    BK_ASSERT(area->has_line || area->line == 0);
    area->record.count = area->line;
    area->record.is_full = false;
    area->kept = area->line;
}

/// All that a line typed is done. If it left an area, `.` types the line again and not its keys, as
/// Neovim: it may have a range.
static void area_leave_line(bk_vim_area_keys *area) {
    BK_ASSERT(area->has_line);
    BK_ASSERT(area->record.keys != NULL);
    area->is_lost = area->line == 0; // It did not fit.
    area_to_line(area);
    area->has_line = false;
    area->line = 0;
}

void bk_vim_area_key(bk_vim_window *window, uint32_t key) {
    bk_vim_area_keys *area = &window->vim->area_keys;
    const bk_vim_pending *pending = &window->pending;
    BK_ASSERT(area->record.keys != NULL);
    BK_ASSERT(area->kept <= area->record.count);
    if (area->has_line && !area_is_inside(window)) area_leave_line(area);
    if (window->mode == BK_VIM_INSERT || window->mode == BK_VIM_REPLACE) return;
    if (window->mode == BK_VIM_COMMAND_LINE) {
        if (area->window != window->id) bk_vim_area_lose(window);
        area_line_key(window, key);
        return;
    }
    area->is_line = false;
    const bool is_first = pending->keys_count == 0 && pending->op == BK_VIM_OP_NONE;
    if (window->mode == BK_VIM_NORMAL && is_first) {
        if (area->window != window->id) bk_vim_area_lose(window);
        area_to_line(area);
        area->is_lost = false;
        area->window = window->id;
    }
    // The keys of another window came in the middle.
    if (area->window != window->id) bk_vim_area_lose(window);
    if (!area->is_lost) bk_vim_record_key(&area->record, key);
}

/// The first key of a command, after its count and its register.
static uint32_t area_command(const bk_vim_repeat *record, uint32_t first) {
    uint32_t at = first;
    BK_ASSERT(first < record->count);
    while (at < record->count) {
        const uint32_t key = record->keys[at];
        if (key != '"' && !(bk_vim_is_digit(key) && (key != '0' || at > first))) return at;
        at += key == '"' ? 2U : 1U;
    }
    return first;
}

/// Whether no key makes the area of a command again. A page is of the lines that were seen.
static bool area_is_lost(const bk_vim_repeat *record, uint32_t command) {
    const uint32_t key = record->keys[command];
    BK_ASSERT(command < record->count);
    if (key == 'g') return command + 1U < record->count && record->keys[command + 1U] == 'v';
    if (bk_vim_key_is_scroll(key) || key == BK_VIM_KEY_BACKSPACE) return true;
    const uint32_t code = key & ~(uint32_t)(BK_VIM_SHIFT | BK_VIM_CONTROL);
    BK_ASSERT(record->count <= record->max);
    if (code == key) return false;
    return code == BK_VIM_KEY_LEFT || code == BK_VIM_KEY_RIGHT || code == BK_VIM_KEY_UP ||
           code == BK_VIM_KEY_DOWN || code == BK_VIM_KEY_HOME || code == BK_VIM_KEY_END;
}

/// Whether the last keys are a `*`, a `#` or one of them after a `g`. As in Neovim, `.` types it
/// again also if it found nothing: where it is typed then there may be a word.
static bool area_is_star(const bk_vim_area_keys *area) {
    const bk_vim_repeat *record = &area->record;
    BK_ASSERT(area->kept <= record->count);
    if (record->count == area->kept) return false;
    uint32_t at = area_command(record, area->kept);
    if (record->keys[at] == 'g' && at + 1U < record->count) at += 1;
    return record->keys[at] == '*' || record->keys[at] == '#';
}

/// The command of the last keys is done, and the area is of them too.
static void area_keep(bk_vim_window *window) {
    bk_vim_area_keys *area = &window->vim->area_keys;
    bk_vim_repeat *record = &area->record;
    BK_ASSERT(area->kept <= record->count);
    if (area->is_lost) return;
    if (record->is_full) { // Some keys are missing, also if the first ones of this command fit.
        bk_vim_area_lose_keys(window);
        return;
    }
    if (record->count == area->kept) return;
    const uint32_t command = area_command(record, area->kept);
    const uint32_t key = record->keys[command];
    if (area_is_lost(record, command)) {
        bk_vim_area_lose_keys(window);
    } else if (key == '@' || key == 'q') {
        record->count = area->kept; // The keys of a macro come one by one.
    } else {
        area->kept = record->count;
    }
    BK_ASSERT(area->kept == record->count);
}

/// The line of a `.` left no area, as with `:normal! v` in two lines, so its operator waits for a
/// motion. The count of the `.` is the one of the operator, as in Neovim.
static void area_operator_waits(bk_vim_window *window) {
    bk_vim_area_keys *area = &window->vim->area_keys;
    bk_vim_pending *pending = &window->pending;
    BK_ASSERT(window->mode != BK_VIM_COMMAND_LINE);
    if (!area->is_repeated || window->vim->typeahead.count > area->below) return;
    if (pending->op == BK_VIM_OP_NONE) return;
    BK_ASSERT(pending->count == 0);
    BK_SEEN(VIM_AREA_WAITS);
    pending->count_before = area->count;
    area->is_repeated = false; // The keys of the `.` are over: what comes is of the motion.
}

void bk_vim_area_done(bk_vim_window *window, bool is_done) {
    bk_vim_area_keys *area = &window->vim->area_keys;
    const bk_vim_pending *pending = &window->pending;
    BK_ASSERT(area->kept <= area->record.count);
    if (window->mode == BK_VIM_COMMAND_LINE) return;
    if (is_done) area_operator_waits(window);
    const bool goes_on = pending->keys_count > 0 || pending->op != BK_VIM_OP_NONE;
    if (is_done && goes_on) return;
    // A command that waits for the clipboard comes again, with all of its keys.
    const bool is_again = window->vim->blocked.keys_again > 0;
    const bool is_left = area->is_line && !area->is_line_done;
    const bool stays = is_done || (bk_vim_is_visual(window->mode) && area_is_star(area));
    if (stays && !is_again && !is_left && !window->is_unhandled) {
        area_keep(window);
    } else {
        area->record.count = area->kept;
    }
    const bool is_line = area->is_line && area->is_line_done && is_done && !is_again;
    if (is_line && !area->has_line && window->vim->frames_count > 0) {
        area->has_line = true;
        area->line = area->is_lost ? 0U : area->kept;
    }
    // The keys of a `.` are over.
    if (window->vim->typeahead.count <= area->below) area->is_repeated = false;
    BK_ASSERT(area->kept == area->record.count);
}

void bk_vim_area_lose(bk_vim_window *window) {
    bk_vim_area_keys *area = &window->vim->area_keys;
    BK_ASSERT(area->record.keys != NULL);
    BK_ASSERT(window->id > 0);
    bk_vim_record_empty(&area->record);
    area->kept = 0;
    area->line = 0;
    area->is_lost = true;
    area->window = window->id;
}

void bk_vim_area_lose_keys(bk_vim_window *window) {
    bk_vim_area_keys *area = &window->vim->area_keys;
    BK_ASSERT(window->id > 0);
    BK_ASSERT(area->record.keys != NULL);
    if (area->window != window->id || !area_is_inside(window)) {
        bk_vim_area_lose(window);
        return;
    }
    area_to_line(area);
    area->is_lost = true;
}

bool bk_vim_area_write(const bk_vim_window *window, bk_vim_repeat *record) {
    const bk_vim_area_keys *area = &window->vim->area_keys;
    BK_ASSERT(record->keys != area->record.keys);
    BK_ASSERT(record->count == 0);
    if (area->is_lost || area->record.is_full || area->window != window->id) return false;
    // Without a key before the command, nobody typed `v`. One of a line has the keys of that one.
    if (area->kept == area->line) return false;
    for (uint32_t index = area->line; index < area->kept; index += 1) {
        bk_vim_record_key(record, area->record.keys[index]);
    }
    record->is_selection = true;
    return true;
}

bool bk_vim_area_again(bk_vim_window *window, const bk_vim_repeat *repeat, uint32_t count) {
    struct blk_vim *vim = window->vim;
    BK_ASSERT(repeat->is_selection);
    BK_ASSERT(repeat->count > 0);
    uint32_t first = 0;
    while (first < repeat->count && count > 0 && bk_vim_is_digit(repeat->keys[first])) first += 1;
    bk_vim_keys keys = bk_vim_keys_open(&vim->scratch);
    if (count > 0) bk_vim_keys_number(&keys, count);
    for (uint32_t index = first; index < repeat->count; index += 1) {
        bk_vim_keys_add(&keys, repeat->keys[index]);
    }
    if (vim->scratch.is_full) return false;
    if (window->insert.one_command != 0) window->insert.one_command_keys = vim->typeahead.count;
    vim->area_keys.is_repeated = true;
    vim->area_keys.count = count;
    vim->area_keys.below = vim->typeahead.count;
    return bk_vim_stuff(vim, keys.all, keys.count, false);
}

void bk_vim_area_fails(bk_vim_window *window) {
    bk_vim_area_keys *area = &window->vim->area_keys;
    BK_ASSERT(window->buffer != NULL);
    // It was a key of the `:normal` of a `.`, whose other keys go on with the area that it left.
    if (area->is_repeated && window->vim->typeahead.count > area->below) return;
    if (area->is_repeated && bk_vim_is_visual(window->mode)) bk_vim_visual_close(window);
    area->is_repeated = false;
    BK_ASSERT(!area->is_repeated);
}

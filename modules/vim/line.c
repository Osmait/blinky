#define BLK_UNSTABLE
#include "vim/line.h"

#include "base/assert.h"

#include "vim/events.h"
#include "vim/ex.h"
#include "vim/histories.h"
#include "vim/insert_parts.h"
#include "vim/kept.h"
#include "vim/key.h"
#include "vim/letters.h"
#include "vim/lines.h"
#include "vim/mappings.h"
#include "vim/names.h"
#include "vim/normal.h"
#include "vim/pending.h"
#include "vim/put.h"
#include "vim/regions.h"
#include "vim/registers.h"
#include "vim/run.h"
#include "vim/scratch.h"
#include "vim/search.h"
#include "vim/structs.h"
#include "vim/targets.h"
#include "vim/typeahead.h"
#include "vim/visual.h"

#include <stdbool.h>
#include <stddef.h>
#include <stdint.h>

static bk_vim_history *line_history(bk_vim_window *window) {
    struct blk_vim *vim = window->vim;
    BK_ASSERT(window->line.kind != 0);
    BK_ASSERT(!window->line.is_confirm);
    return window->line.kind == ':' ? &vim->commands_done : &vim->searches_done;
}

void bk_vim_line_open(bk_vim_window *window, uint32_t kind, bk_vim_text text, uint32_t count) {
    bk_vim_command_line *line = &window->line;
    BK_ASSERT(kind == ':' || kind == '/' || kind == '?');
    BK_ASSERT(window->mode != BK_VIM_COMMAND_LINE);
    line->kind = kind;
    line->is_literal = false;
    line->letters_missing = 0;
    line->paste = BK_VIM_PASTE_NONE;
    line->is_confirm = false;
    line->has_typed = false;
    line->has_area = false;
    const bool is_set = bk_vim_kept_set(&line->text, text);
    BK_ASSERT(is_set);
    line->cursor = line->text.size;
    line->history_at = BK_VIM_NOWHERE;
    line->history_start.size = 0;
    line->origin = window->cursor;
    line->count = count;
    window->line_mode = window->mode;
    window->mode = BK_VIM_COMMAND_LINE;
}

static void line_close(bk_vim_window *window) {
    struct blk_vim *vim = window->vim;
    const bool is_search = window->line.kind != ':';
    BK_ASSERT(window->mode == BK_VIM_COMMAND_LINE);
    BK_ASSERT(window->line_mode != BK_VIM_COMMAND_LINE);
    window->mode = window->line_mode;
    window->line.text.size = 0;
    window->line.cursor = 0;
    if (is_search && vim->search.is_typing) {
        vim->search.is_typing = false;
        bk_vim_search_tell(window);
    }
    const uint32_t size = bk_vim_size(window);
    window->cursor = window->line.origin < size ? window->line.origin : size;
    // Somebody else may have taken its letter away meanwhile.
    if (window->mode == BK_VIM_NORMAL) {
        window->cursor = bk_vim_byte_on_letter(window, bk_vim_place_of(window, window->cursor));
    }
}

void bk_vim_line_cancel(bk_vim_window *window) {
    BK_ASSERT(window->mode == BK_VIM_COMMAND_LINE);
    if (window->line.is_confirm) {
        bk_vim_confirm_end(window);
        return;
    }
    line_close(window);
    bk_vim_pending_clear(window);
    BK_ASSERT(window->cursor <= bk_vim_size(window));
}

/// The operator goes in a unit of its own, which asks for its room, and after the steps of an undo
/// that wait among the keys. They are the ones over the first `keys`.
static bool line_held_later(bk_vim_window *window, uint32_t keys) {
    struct blk_vim *vim = window->vim;
    BK_ASSERT(window->held.is_held);
    BK_ASSERT(keys <= vim->typeahead.count);
    if (!bk_vim_ex_open(window, (bk_vim_text){0})) return false;
    vim->frames[vim->frames_count - 1U].keys_below = keys;
    return true;
}

static bool line_run(bk_vim_window *window) {
    struct blk_vim *vim = window->vim;
    const bk_vim_text line = bk_vim_text_keep(&vim->scratch, bk_vim_kept_text(&window->line.text));
    const uint32_t kind = window->line.kind;
    const uint32_t count = window->line.count;
    const bool is_typed = window->line.has_typed;
    BK_ASSERT(kind == ':' || kind == '/' || kind == '?');
    if (vim->scratch.is_full) return false;
    // As in Vim, a command that is all of a mapping or of a macro is not there, and a search is.
    if (is_typed || kind != ':') {
        bk_vim_history_add(line_history(window), line, (uint8_t)kind, vim->options.history);
    }
    line_close(window);
    BK_ASSERT(window->mode != BK_VIM_COMMAND_LINE);
    window->pending.line = line;
    window->pending.line_at = window->pending.keys_count;
    if (kind != ':') return bk_vim_search_run(window, line, kind == '/', count);
    // A line inside of a `:normal` leaves the operator that waits for that one.
    if (window->pending.op != BK_VIM_OP_NONE || vim->frames_count == 0) {
        window->held = (bk_vim_held){.pending = window->pending,
            .from = bk_vim_place_of(window, window->cursor),
            .from_byte = window->cursor,
            .frames = vim->frames_count,
            .want = window->command_want,
            .is_held = window->pending.op != BK_VIM_OP_NONE};
    }
    bk_vim_pending_clear(window);
    const uint32_t keys = vim->typeahead.count;
    if (!bk_vim_ex_type(window, line, is_typed)) return false;
    // The keys of a `:normal` are not done yet.
    if (!window->held.is_held || vim->frames_count > window->held.frames) return true;
    // An undo is asked for alone, and it cannot be taken back.
    if (vim->room.has_edits && !vim->room.is_asked) return line_held_later(window, keys);
    return bk_vim_line_held(window);
}

bool bk_vim_line_held(bk_vim_window *window) {
    bk_vim_place from = window->held.from;
    const bk_vim_mode mode = window->mode;
    BK_ASSERT(window->held.is_held);
    window->held.is_held = false;
    if (mode != BK_VIM_NORMAL && !bk_vim_is_visual(mode)) return true;
    if (window->vim->blocked.number != 0) return true;
    window->pending = window->held.pending;
    window->command_want = window->held.want;
    // The step of undo of the line has nothing, or an undo ended it: the operator starts its own.
    if (window->change_depth > 0 && !window->change_has_edits) bk_vim_run_finish(window);
    const bk_vim_operator op = window->pending.op;
    BK_ASSERT(op != BK_VIM_OP_NONE);
    if (bk_vim_is_visual(mode)) { // What the command left selected is the text.
        const bk_vim_region area = bk_vim_visual_take(window, op);
        return bk_vim_operate_pending(window, &area);
    }
    if (from.row > bk_vim_row_last(window)) return false;
    if (from.column > bk_vim_line_size(window, from.row)) return false;
    from = bk_vim_in_line(window, from); // The command may have changed the letters before it.
    const bk_vim_target target = {
        .place = bk_vim_place_of(window, window->cursor), .reach = BK_VIM_EXCLUSIVE};
    // The command may have changed the text, and then there may be no letter there.
    from = bk_vim_in_line(window, from);
    window->cursor = bk_vim_byte_on_letter(window, from);
    const bk_vim_region region = bk_vim_region_to(window, op, from, &target);
    return bk_vim_operate_pending(window, &region);
}

void bk_vim_line_held_waits(bk_vim_window *window) {
    bk_vim_held *held = &window->held;
    BK_ASSERT(window->buffer != NULL);
    if (!held->is_held) return;
    const bool has_row = held->from.row <= bk_vim_row_last(window);
    const bool has_place = has_row && held->from.column <= bk_vim_line_size(window, held->from.row);
    held->from_byte = has_place ? bk_vim_byte_of(window, held->from) : BK_VIM_NOWHERE;
    BK_ASSERT(!has_place || held->from_byte <= bk_vim_size(window));
}

/// The text changed: `'incsearch'` shows where it is.
static void line_changed(bk_vim_window *window) {
    const bk_vim_command_line *line = &window->line;
    BK_ASSERT(line->cursor <= line->text.size);
    BK_ASSERT(window->mode == BK_VIM_COMMAND_LINE);
    if (line->kind == ':' || !window->vim->options.searches_typing) return;
    bk_vim_search_type(window, bk_vim_kept_text(&line->text), line->kind == '/');
}

/// Puts a text in the place of the one between two places, and the cursor after it.
static bool line_change(bk_vim_window *window, uint32_t start, uint32_t end, bk_vim_text text) {
    bk_vim_command_line *line = &window->line;
    BK_ASSERT(start <= end);
    BK_ASSERT(end <= line->text.size);
    if (!bk_vim_kept_change(&line->text, start, end, text)) {
        window->vim->scratch.is_full = true;
        return false;
    }
    line->cursor = start + text.size;
    line_changed(window);
    return true;
}

bool bk_vim_line_text(bk_vim_window *window, bk_vim_text text) {
    BK_ASSERT(window->mode == BK_VIM_COMMAND_LINE);
    BK_ASSERT(window->buffer != NULL);
    if (window->line.is_confirm) return text.size == 0;
    return line_change(window, window->line.cursor, window->line.cursor, text);
}

static bool line_letter(bk_vim_window *window, uint32_t letter) {
    bk_vim_build build = bk_vim_build_open(&window->vim->scratch);
    BK_ASSERT(letter < BK_VIM_KEY_FIRST);
    BK_ASSERT(!window->line.is_confirm);
    bk_vim_build_letter(&build, letter);
    return bk_vim_line_text(window, bk_vim_build_text(&build));
}

/// The keys after CTRL-V: a letter as it is, or the digits of one.
static bool line_literal(bk_vim_window *window, uint32_t key) {
    bk_vim_literal made = {0};
    BK_ASSERT(window->line.is_literal);
    BK_ASSERT(window->mode == BK_VIM_COMMAND_LINE);
    if (!bk_vim_literal_key(&window->insert, key, &made)) return true;
    window->line.is_literal = false;
    if (made.code == BK_VIM_NOWHERE) return true;
    if (!line_letter(window, bk_vim_literal_letter(made.code))) return false;
    return made.rest == BK_VIM_NOWHERE || bk_vim_stuff(window->vim, &made.rest, 1, false);
}

/// How much of a word is typed already before the cursor of the line. CTRL-R CTRL-W puts the rest,
/// if `'incsearch'` is on.
static uint32_t line_typed_part(const bk_vim_window *window, bk_vim_text word) {
    const bk_vim_keywords *keywords = &window->buffer->options.keywords;
    const bk_vim_text line = bk_vim_kept_text(&window->line.text);
    const uint32_t cursor = window->line.cursor;
    uint32_t at = cursor;
    BK_ASSERT(cursor <= line.size);
    if (!window->vim->options.searches_typing) return 0;
    while (at > 0) {
        const uint32_t before = bk_vim_step_back(line, at);
        if (bk_vim_letter_kind(keywords, bk_vim_letter_in(line, before), false) < 2U) break;
        at = before;
    }
    BK_ASSERT(at <= cursor);
    const bk_vim_text typed = bk_vim_text_part(line, at, cursor);
    const bool folds = window->vim->options.ignores_case;
    for (uint32_t index = 0; index < typed.size; index += 1) {
        if (index == word.size) return 0;
        const uint8_t own = typed.bytes[index];
        const uint8_t other = word.bytes[index];
        if (own != other && (!folds || bk_vim_lower(own) != bk_vim_lower(other))) return 0;
    }
    return typed.size;
}

/// CTRL-W, CTRL-A, CTRL-L and CTRL-F after CTRL-R: what is under the cursor of the window. The line
/// fails if it is not there: a command never runs without a piece of it.
static bool line_under(bk_vim_window *window, uint32_t key) {
    const uint32_t size = bk_vim_size(window);
    const uint32_t origin = window->line.origin < size ? window->line.origin : size;
    const bk_vim_place at = bk_vim_place_of(window, origin);
    bk_vim_text text = {0};
    BK_ASSERT(window->mode == BK_VIM_COMMAND_LINE);
    BK_ASSERT(window->line.paste == BK_VIM_PASTE_NONE);
    if (key == BK_VIM_CTRL('l')) {
        text = bk_vim_line(window, at.row);
    } else if (key == BK_VIM_CTRL('f')) {
        uint32_t after = 0;
        if (!bk_vim_name_under(window, at, false, &text, &after)) return false;
    } else if (!bk_vim_search_under(window, at, key == BK_VIM_CTRL('a'), &text)) {
        return false;
    }
    if (window->vim->scratch.is_full) return false;
    const uint32_t typed = key == BK_VIM_CTRL('w') ? line_typed_part(window, text) : 0U;
    return bk_vim_line_text(window, bk_vim_text_part(text, typed, text.size));
}

/// The register after CTRL-R, without the end of its last line.
static bool line_register(bk_vim_window *window, uint32_t key) {
    bk_vim_command_line *line = &window->line;
    const bk_vim_paste paste = line->paste;
    bk_vim_register_text text = {0};
    bool is_good = false;
    BK_ASSERT(paste != BK_VIM_PASTE_NONE);
    BK_ASSERT(window->mode == BK_VIM_COMMAND_LINE);
    if (bk_vim_paste_takes(window, &line->paste, key, &is_good)) return is_good;
    line->paste = BK_VIM_PASTE_NONE;
    const bool is_under = key == BK_VIM_CTRL('w') || key == BK_VIM_CTRL('a') ||
                          key == BK_VIM_CTRL('l') || key == BK_VIM_CTRL('f');
    if (is_under) return line_under(window, key);
    if (!bk_vim_key_is_letter(key) || !bk_vim_register_is_name(key)) {
        bk_vim_ring(window);
        return true;
    }
    if (key == '.' && !window->vim->has_insert_last) return bk_vim_put_untyped(window);
    const bk_vim_source source = bk_vim_register_source(window, key, &text);
    if (source == BK_VIM_SOURCE_WAITS) line->paste = paste; // The name is typed again then.
    const bool is_last = key == ':' || key == '/';
    if (source == BK_VIM_SOURCE_NONE && is_last) return bk_vim_put_nothing(window, key);
    if (source != BK_VIM_SOURCE_TEXT) return true;
    uint32_t size = text.text.size;
    if (size > 0 && text.text.bytes[size - 1U] == '\n') size -= 1;
    return bk_vim_line_text(window, bk_vim_text_part(text.text, 0, size));
}

/// Where the word before the cursor starts.
static uint32_t line_word_before(bk_vim_text text, uint32_t cursor) {
    uint32_t at = cursor;
    BK_ASSERT(cursor <= text.size);
    while (at > 0 && text.bytes[at - 1U] == ' ') at -= 1;
    const uint32_t end = at;
    while (at > 0) {
        const uint8_t byte = text.bytes[at - 1U];
        if (!bk_vim_is_alpha(byte) && !bk_vim_is_digit(byte) && byte != '_' && byte < 0x80U) break;
        at -= 1;
    }
    BK_ASSERT(at <= end);
    return at == end && at > 0 ? bk_vim_step_before(text, at) : at;
}

/// The start of a word between blanks, before the cursor or after it.
static uint32_t line_big_word(bk_vim_text text, uint32_t cursor, bool is_back) {
    uint32_t at = cursor;
    BK_ASSERT(cursor <= text.size);
    if (at == (is_back ? 0U : text.size)) return at;
    do {
        at = is_back ? at - 1U : at + 1U;
        if (at == 0 || at == text.size) break;
    } while (is_back ? text.bytes[at - 1U] != ' ' || text.bytes[at] == ' '
                     : text.bytes[at] != ' ' || text.bytes[at - 1U] == ' ');
    BK_ASSERT(at <= text.size);
    return at;
}

/// A line that was typed before. With `by_start`, only the ones that start as the one of now.
static bool line_old(bk_vim_window *window, bool is_back, bool by_start) {
    bk_vim_command_line *line = &window->line;
    const bk_vim_history *history = line_history(window);
    if (line->history_at == BK_VIM_NOWHERE) {
        (void)bk_vim_kept_set(&line->history_start, bk_vim_kept_text(&line->text));
    }
    const bk_vim_text start = bk_vim_kept_text(&line->history_start);
    // The history is of all the windows, and another one may have made it shorter.
    uint32_t at = line->history_at < history->count ? line->history_at : history->count;
    while (at != (is_back ? 0U : history->count)) {
        at = is_back ? at - 1U : at + 1U;
        const bk_vim_text found = at == history->count ? start : bk_vim_history_line(history, at);
        if (at == history->count || !by_start || bk_vim_text_starts(found, start)) {
            const bool is_old = at < history->count;
            line->history_at = is_old ? at : BK_VIM_NOWHERE;
            // One that was typed after a `/` may come back after a `?`.
            const bk_vim_text text = is_old ? bk_vim_history_line_after(history, at,
                                                  (uint8_t)line->kind, &window->vim->scratch)
                                            : found;
            return line_change(window, 0, line->text.size, text);
        }
    }
    BK_ASSERT(line->cursor <= line->text.size);
    return true;
}

/// The keys that take something out.
static bool line_take(bk_vim_window *window, uint32_t key) {
    const bk_vim_text text = bk_vim_kept_text(&window->line.text);
    const uint32_t cursor = window->line.cursor;
    const bk_vim_text nothing = {0};
    BK_ASSERT(cursor <= text.size);
    BK_ASSERT(window->mode == BK_VIM_COMMAND_LINE);
    if (key == BK_VIM_CTRL('u')) return line_change(window, 0, cursor, nothing);
    if (key == BK_VIM_CTRL('w')) {
        return line_change(window, line_word_before(text, cursor), cursor, nothing);
    }
    if (key == BK_VIM_KEY_DELETE && cursor < text.size) {
        return line_change(window, cursor, bk_vim_step_after(text, cursor), nothing);
    }
    if (key != BK_VIM_KEY_DELETE && text.size == 0) {
        bk_vim_line_cancel(window);
        return true;
    }
    if (cursor == 0) return true;
    return line_change(window, bk_vim_step_before(text, cursor), cursor, nothing);
}

/// The keys that move. False if it is none of them.
static bool line_move(bk_vim_window *window, uint32_t key) {
    bk_vim_command_line *line = &window->line;
    const bk_vim_text text = bk_vim_kept_text(&line->text);
    const uint32_t code = bk_vim_key_code(key);
    const uint32_t modifiers = key & BK_VIM_MODIFIERS;
    BK_ASSERT(line->cursor <= text.size);
    const bool is_side = code == BK_VIM_KEY_LEFT || code == BK_VIM_KEY_RIGHT;
    if (is_side && (modifiers == BK_VIM_SHIFT || modifiers == BK_VIM_CONTROL)) {
        line->cursor = line_big_word(text, line->cursor, code == BK_VIM_KEY_LEFT);
    } else if (key == BK_VIM_KEY_LEFT) {
        if (line->cursor > 0) line->cursor = bk_vim_step_before(text, line->cursor);
    } else if (key == BK_VIM_KEY_RIGHT) {
        if (line->cursor < text.size) line->cursor = bk_vim_step_after(text, line->cursor);
    } else if (key == BK_VIM_KEY_HOME || key == BK_VIM_CTRL('b')) {
        line->cursor = 0;
    } else if (key == BK_VIM_KEY_END || key == BK_VIM_CTRL('e')) {
        line->cursor = text.size;
    } else {
        return false;
    }
    BK_ASSERT(line->cursor <= text.size);
    return true;
}

/// The keys that write nothing.
/// The two letters of a CTRL-K, which write nothing here, as in an insert.
static bool line_digraph(bk_vim_window *window, uint32_t key) {
    bk_vim_command_line *line = &window->line;
    BK_ASSERT(line->letters_missing > 0);
    BK_ASSERT(line->letters_missing <= 2);
    const bool is_left = key == BK_VIM_KEY_ESCAPE || key == BK_VIM_CTRL('c');
    line->letters_missing = is_left ? 0U : line->letters_missing - 1U;
    if (is_left || line->letters_missing > 0) return true;
    bk_vim_fail(window, BK_VIM_TEXT("CTRL-K is not here"), (bk_vim_text){0});
    return true;
}

static bool line_command(bk_vim_window *window, uint32_t key, bool is_typed) {
    BK_ASSERT(!bk_vim_key_is_letter(key));
    BK_ASSERT(window->mode == BK_VIM_COMMAND_LINE);
    if (line_move(window, key)) return true;
    switch (key) {
    case BK_VIM_KEY_ESCAPE:
    case BK_VIM_CTRL('['):
        // As in Vim, only who types it leaves. In a mapping, a macro or a `:normal` it is an Enter.
        if (!is_typed) return line_run(window);
        bk_vim_line_cancel(window);
        return true;
    case BK_VIM_CTRL('c'):
        bk_vim_line_cancel(window);
        return true;
    case BK_VIM_KEY_ENTER:
    case BK_VIM_CTRL('m'):
    case BK_VIM_CTRL('j'):
        return line_run(window);
    case BK_VIM_KEY_BACKSPACE:
    case BK_VIM_CTRL('h'):
    case BK_VIM_KEY_DELETE:
    case BK_VIM_CTRL('w'):
    case BK_VIM_CTRL('u'):
        return line_take(window, key);
    case BK_VIM_CTRL('v'):
    case BK_VIM_CTRL('q'):
        bk_vim_literal_open(&window->insert);
        window->line.is_literal = true;
        return true;
    case BK_VIM_CTRL('r'):
        window->line.paste = BK_VIM_PASTE_NAME;
        return true;
    case BK_VIM_CTRL('k'):
        window->line.letters_missing = 2;
        return true;
    case BK_VIM_KEY_TAB:
        return line_letter(window, '\t');
    case BK_VIM_KEY_UP:
    case BK_VIM_KEY_DOWN:
        return line_old(window, key == BK_VIM_KEY_UP, true);
    case BK_VIM_KEY_PAGE_UP:
    case BK_VIM_CTRL('p'):
        return line_old(window, true, false);
    case BK_VIM_KEY_PAGE_DOWN:
    case BK_VIM_CTRL('n'):
        return line_old(window, false, false);
    default:
        break;
    }
    if (is_typed) window->is_unhandled = true;
    return true;
}

bool bk_vim_line_key(bk_vim_window *window, uint32_t key, bool is_typed) {
    BK_ASSERT(window->mode == BK_VIM_COMMAND_LINE);
    BK_ASSERT(window->buffer != NULL);
    if (window->line.is_confirm) return bk_vim_confirm_key(window, key);
    if (is_typed) window->line.has_typed = true;
    if (window->line.is_literal) return line_literal(window, key);
    if (window->line.paste != BK_VIM_PASTE_NONE) return line_register(window, key);
    if (window->line.letters_missing > 0) return line_digraph(window, key);
    if (bk_vim_map_is_forgotten(&window->vim->mappings, BK_VIM_MAP_LINE, key)) {
        window->is_unhandled = is_typed;
        return true;
    }
    if (bk_vim_key_is_letter(key)) return line_letter(window, key);
    return line_command(window, key, is_typed);
}

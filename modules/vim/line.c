#define BLK_UNSTABLE
#include "vim/line.h"

#include "base/assert.h"

#include "vim/ex.h"
#include "vim/histories.h"
#include "vim/kept.h"
#include "vim/key.h"
#include "vim/letters.h"
#include "vim/lines.h"
#include "vim/mappings.h"
#include "vim/normal.h"
#include "vim/pending.h"
#include "vim/put.h"
#include "vim/regions.h"
#include "vim/registers.h"
#include "vim/scratch.h"
#include "vim/search.h"
#include "vim/structs.h"
#include "vim/targets.h"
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
    line->is_register = false;
    line->is_confirm = false;
    const bool is_set = bk_vim_kept_set(&line->text, text);
    BK_ASSERT(is_set);
    line->cursor = line->text.size;
    line->history_at = line_history(window)->count;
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

static bool line_run(bk_vim_window *window) {
    struct blk_vim *vim = window->vim;
    const bk_vim_text line = bk_vim_text_keep(&vim->scratch, bk_vim_kept_text(&window->line.text));
    const uint32_t kind = window->line.kind;
    const uint32_t count = window->line.count;
    BK_ASSERT(kind == ':' || kind == '/' || kind == '?');
    if (vim->scratch.is_full) return false;
    bk_vim_history_add(line_history(window), line, vim->options.history);
    line_close(window);
    BK_ASSERT(window->mode != BK_VIM_COMMAND_LINE);
    window->pending.line = line;
    if (kind != ':') return bk_vim_search_run(window, line, kind == '/', count);
    window->held = (bk_vim_held){.pending = window->pending,
        .from = bk_vim_place_of(window, window->cursor),
        .frames = vim->frames_count,
        .is_held = window->pending.op != BK_VIM_OP_NONE};
    bk_vim_pending_clear(window);
    if (!bk_vim_ex_type(window, line)) return false;
    // The keys of a `:normal` are not done yet.
    if (!window->held.is_held || vim->frames_count > window->held.frames) return true;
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
    window->cursor = bk_vim_byte_of(window, from);
    const bk_vim_region region = bk_vim_region_to(window, op, from, &target);
    return bk_vim_operate_pending(window, &region);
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

/// The letter after CTRL-V, as it is.
static bool line_literal(bk_vim_window *window, uint32_t key) {
    BK_ASSERT(window->line.is_literal);
    BK_ASSERT(window->mode == BK_VIM_COMMAND_LINE);
    window->line.is_literal = false;
    if (key == BK_VIM_KEY_ENTER) return line_letter(window, '\r');
    if (key == BK_VIM_KEY_TAB) return line_letter(window, '\t');
    if (key == BK_VIM_KEY_ESCAPE) return line_letter(window, 0x1B);
    if (bk_vim_key_is_letter(key)) return line_letter(window, key);
    const uint32_t code = bk_vim_key_code(key);
    const bool is_control = (key & BK_VIM_MODIFIERS) == BK_VIM_CONTROL && bk_vim_is_alpha(code);
    return !is_control || line_letter(window, code & 0x1FU);
}

/// The register after CTRL-R, without the end of its last line.
static bool line_register(bk_vim_window *window, uint32_t key) {
    bk_vim_register_text text = {0};
    BK_ASSERT(window->line.is_register);
    BK_ASSERT(window->mode == BK_VIM_COMMAND_LINE);
    if (!bk_vim_key_is_letter(key) || !bk_vim_register_is_name(key)) {
        window->line.is_register = false;
        return true;
    }
    const bk_vim_source source = bk_vim_register_source(window, key, &text);
    if (source == BK_VIM_SOURCE_WAITS) return true; // The name is typed again after the answer.
    window->line.is_register = false;
    if (source == BK_VIM_SOURCE_NONE) return true;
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
    BK_ASSERT(line->history_at <= history->count);
    if (line->history_at == history->count) {
        (void)bk_vim_kept_set(&line->history_start, bk_vim_kept_text(&line->text));
    }
    const bk_vim_text start = bk_vim_kept_text(&line->history_start);
    uint32_t at = line->history_at;
    while (at != (is_back ? 0U : history->count)) {
        at = is_back ? at - 1U : at + 1U;
        const bk_vim_text found = at == history->count ? start : bk_vim_history_line(history, at);
        if (at == history->count || !by_start || bk_vim_text_starts(found, start)) {
            line->history_at = at;
            return line_change(window, 0, line->text.size, found);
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
static bool line_command(bk_vim_window *window, uint32_t key, bool is_typed) {
    const bk_vim_mappings *mappings = &window->vim->mappings;
    BK_ASSERT(!bk_vim_key_is_letter(key));
    BK_ASSERT(window->mode == BK_VIM_COMMAND_LINE);
    if (line_move(window, key)) return true;
    switch (key) {
    case BK_VIM_KEY_ESCAPE:
    case BK_VIM_CTRL('['):
    case BK_VIM_CTRL('c'):
        if (key == BK_VIM_CTRL('c') && bk_vim_map_is_forgotten(mappings, BK_VIM_MAP_LINE, key)) {
            break;
        }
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
        window->line.is_literal = true;
        return true;
    case BK_VIM_CTRL('r'):
        window->line.is_register = true;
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
    if (window->line.is_literal) return line_literal(window, key);
    if (window->line.is_register) return line_register(window, key);
    if (bk_vim_key_is_letter(key)) return line_letter(window, key);
    return line_command(window, key, is_typed);
}

// The commands that start with `g`, `z`, `Z`, `[` or `]`.
#define BLK_UNSTABLE
#include "base/assert.h"
#include "base/utf8.h"

#include "vim/changes.h"
#include "vim/edits.h"
#include "vim/events.h"
#include "vim/ex.h"
#include "vim/insert.h"
#include "vim/jumps.h"
#include "vim/key.h"
#include "vim/lines.h"
#include "vim/names.h"
#include "vim/normal.h"
#include "vim/operators.h"
#include "vim/pending.h"
#include "vim/put.h"
#include "vim/scratch.h"
#include "vim/screen.h"
#include "vim/search.h"
#include "vim/structs.h"
#include "vim/targets.h"
#include "vim/visual.h"

#include <stdbool.h>
#include <stddef.h>
#include <stdint.h>

static bool prefixed_move(bk_vim_window *window, bk_vim_move move) {
    bk_vim_move own = move;
    bk_vim_target target = {0};
    own.op = window->pending.op;
    own.count = bk_vim_count_typed(window);
    BK_ASSERT(own.motion != BK_VIM_MOTION_NONE);
    if (!bk_vim_motion_find(window, &own, &target)) return false;
    BK_ASSERT(target.place.row <= bk_vim_row_last(window));
    return bk_vim_motion_done(window, &target);
}

static bk_vim_operator prefixed_operator(const bk_vim_window *window, uint32_t key) {
    BK_ASSERT(key != BK_VIM_NOWHERE);
    BK_ASSERT(BK_VIM_OP_NONE == 0);
    switch (key) {
    case '~':
        return BK_VIM_OP_TILDE;
    case 'u':
        return BK_VIM_OP_LOWER;
    case 'U':
        return BK_VIM_OP_UPPER;
    case '?':
        return BK_VIM_OP_ROT13;
    case 'q': // The app says how: a language server, or the length of the lines.
        return BK_VIM_OP_FORMAT;
    case 'w':
        return window->buffer->options.text_width > 0 ? BK_VIM_OP_WRAP : BK_VIM_OP_FORMAT;
    case '@':
        return BK_VIM_OP_MISSING;
    default:
        return BK_VIM_OP_NONE;
    }
}

/// `gi`, where the last insert ended, `gI`, in the first column, and `gR`, which is `R`.
static bool prefixed_insert(bk_vim_window *window, uint32_t key) {
    BK_ASSERT(window->mode == BK_VIM_NORMAL);
    BK_ASSERT(key == 'i' || key == 'I' || key == 'R');
    if (key == 'I') {
        window->cursor = bk_vim_line_start(window, bk_vim_place_of(window, window->cursor).row);
    } else if (key == 'i') {
        const bk_vim_mark *mark = &window->buffer->specials[BK_VIM_MARK_INSERT];
        const uint32_t place = bk_vim_mark_place(window, mark);
        if (place != BK_VIM_NOWHERE) window->cursor = place;
        // `.` is an `i`, where the cursor is.
        BK_ASSERT(window->pending.keys_count > 0);
        window->pending.repeats = (uint64_t)1 << (window->pending.keys_count - 1U);
    }
    bk_vim_change_begin(window);
    const bool is_open = bk_vim_insert_open(
        window, BK_VIM_INSERT_PLAIN, bk_vim_count(window), key == 'R');
    if (!is_open) bk_vim_change_end(window);
    return bk_vim_changed(window, is_open);
}

/// `ga` and `g8`: what the letter is.
static bool prefixed_say_letter(bk_vim_window *window, bool as_bytes) {
    const bk_vim_place at = bk_vim_place_of(window, window->cursor);
    const uint32_t size = bk_vim_letter_after(window, at) - at.column;
    const bk_vim_text letter = bk_vim_copy(window, window->cursor, window->cursor + size);
    if (window->vim->scratch.is_full) return false;
    bk_vim_build build = bk_vim_build_open(&window->vim->scratch);
    if (size == 0) {
        bk_vim_build_add(&build, BK_VIM_TEXT("NUL"));
    } else if (as_bytes) {
        for (uint32_t byte = 0; byte < size; byte += 1) {
            if (byte > 0) bk_vim_build_letter(&build, ' ');
            if (letter.bytes[byte] < 16U) bk_vim_build_letter(&build, '0');
            bk_vim_build_number(&build, letter.bytes[byte], 16);
        }
    } else {
        const uint32_t point = bk_utf8_point(letter.bytes);
        bk_vim_build_letter(&build, '<');
        bk_vim_build_letter(&build, point);
        bk_vim_build_add(&build, BK_VIM_TEXT("> "));
        bk_vim_build_number(&build, point, 10);
        bk_vim_build_add(&build, point < 16U ? BK_VIM_TEXT(", Hex 0") : BK_VIM_TEXT(", Hex "));
        bk_vim_build_number(&build, point, 16);
        bk_vim_build_add(&build, point < 64U ? BK_VIM_TEXT(", Oct 0") : BK_VIM_TEXT(", Oct "));
        bk_vim_build_number(&build, point, 8);
    }
    bk_vim_say(window, BK_VIM_SAYS, bk_vim_build_text(&build));
    BK_ASSERT(window->message.size > 0 || window->vim->scratch.is_full);
    return true;
}

/// After an operator: another motion, or the doubled form, as `g~g~`.
static bool prefixed_operator_key(bk_vim_window *window, uint32_t key) {
    const bk_vim_operator op = window->pending.op;
    BK_ASSERT(op != BK_VIM_OP_NONE);
    BK_ASSERT(op <= BK_VIM_OP_ACTION);
    if (key == 'n' || key == 'N') {
        return bk_vim_pending_add(window, key, true) && bk_vim_search_select(window, key == 'N');
    }
    if (prefixed_operator(window, key) != op || key != window->pending.op_key) return false;
    if (!bk_vim_pending_add(window, key, true)) return false;
    return bk_vim_changed(window, bk_vim_operate_lines(window, op, bk_vim_count(window)));
}

/// `gq` and `g~`, `zf`: with an area it is done, and without one it waits for the motion.
static bool prefixed_start(bk_vim_window *window, uint32_t key, bk_vim_operator op) {
    BK_ASSERT(op != BK_VIM_OP_NONE);
    BK_ASSERT(window->pending.op == BK_VIM_OP_NONE);
    if (!bk_vim_pending_add(window, key, true)) return false;
    if (bk_vim_is_visual(window->mode)) return bk_vim_visual_operate(window, op);
    bk_vim_pending_operator(window, op, key);
    return true;
}

static bool prefixed_put(bk_vim_window *window, uint32_t key, bk_vim_put_how how) {
    bk_vim_put_how own = how;
    BK_ASSERT(key == 'p' || key == 'P');
    BK_ASSERT(window->pending.op == BK_VIM_OP_NONE);
    // Only the plain `P` leaves the registers.
    if (bk_vim_is_visual(window->mode)) return bk_vim_visual_put(window, &how, false);
    own.reg = window->pending.reg;
    own.count = bk_vim_count(window);
    const bool is_done = bk_vim_put(window, &own);
    if (!is_done && !window->vim->scratch.is_full) bk_vim_command_changed(window, NULL);
    return bk_vim_changed(window, is_done);
}

/// `g;` and `g,`. They are no motions, and no jumps either.
static bool prefixed_change_go(bk_vim_window *window, uint32_t key) {
    uint32_t place = 0;
    BK_ASSERT(key == ';' || key == ',');
    if (bk_vim_is_visual(window->mode)) return false;
    if (!bk_vim_changes_go(window, bk_vim_count(window), key == ';', &place)) return false;
    BK_ASSERT(place <= bk_vim_size(window));
    const bk_vim_target target = {.place = bk_vim_place_of(window, place)};
    return bk_vim_motion_done(window, &target);
}

/// The ones that change the text or the area.
static bool prefixed_g_change(bk_vim_window *window, uint32_t key) {
    const uint32_t count = bk_vim_count(window);
    const bool is_visual = bk_vim_is_visual(window->mode);
    BK_ASSERT(count > 0);
    if (!bk_vim_pending_add(window, key, key != 'v')) return false;
    switch (key) {
    case 'J':
        if (is_visual) return bk_vim_visual_join(window, false);
        return bk_vim_changed(window, bk_vim_join_here(window, false));
    case 'p':
    case 'P':
        return prefixed_put(
            window, key, (bk_vim_put_how){.is_before = key == 'P', .goes_after = true});
    case 'v':
        return bk_vim_ended(window, bk_vim_visual_again(window));
    case 'i':
    case 'I':
    case 'R':
        return !is_visual && prefixed_insert(window, key);
    case 'n':
    case 'N':
        return bk_vim_search_select(window, key == 'N');
    case BK_VIM_CTRL('a'):
        return is_visual && bk_vim_visual_add(window, count, true);
    case BK_VIM_CTRL('x'):
        return is_visual && bk_vim_visual_add(window, -(int64_t)count, true);
    case '&':
        bk_vim_pending_clear(window);
        return bk_vim_ex_run(window, BK_VIM_TEXT("%s//~/&"));
    case '-':
    case '+':
        return !is_visual && bk_vim_ended(window, bk_vim_undo(window, count, key == '+', false));
    default:
        break;
    }
    BK_ASSERT(window->pending.op == BK_VIM_OP_NONE);
    return false;
}

static bool prefixed_g(bk_vim_window *window, uint32_t key) {
    const bk_vim_motion motion = bk_vim_motion_after_g(key);
    BK_ASSERT(window->pending.await == BK_VIM_AWAIT_NONE);
    BK_ASSERT(window->pending.keys_count > 0);
    if (motion != BK_VIM_MOTION_NONE) {
        return bk_vim_pending_add(window, key, true) &&
               prefixed_move(window, (bk_vim_move){.motion = motion});
    }
    if (key == '\'' || key == '`') { // As without the `g`, but it is not a jump.
        window->pending.prefix = 'g';
        return bk_vim_await_letter(window, key);
    }
    if (window->pending.op != BK_VIM_OP_NONE) return prefixed_operator_key(window, key);
    const bk_vim_operator op = prefixed_operator(window, key);
    if (op != BK_VIM_OP_NONE) return prefixed_start(window, key, op);
    if (key == 'r') { // Without tabs, over which it would write the columns, it is the plain one.
        return bk_vim_await_letter(window, key);
    }
    if (key == ';' || key == ',') return prefixed_change_go(window, key);
    if (key == 'f' || key == 'F') return bk_vim_name_open(window, BK_VIM_TEXT("edit"), key == 'F');
    if (key == 'x') return bk_vim_name_open_outside(window);
    if (key == 'a' || key == '8') {
        return bk_vim_ended(window, prefixed_say_letter(window, key == '8'));
    }
    return prefixed_g_change(window, key);
}

/// `zt` and the others that scroll.
static bool prefixed_z_scroll(bk_vim_window *window, uint32_t key) {
    const uint32_t typed = bk_vim_count_typed(window);
    BK_ASSERT(window->pending.op == BK_VIM_OP_NONE);
    if (typed > 0) {
        const uint32_t last = bk_vim_row_last(window);
        bk_vim_place at = bk_vim_place_of(window, window->cursor);
        if (typed - 1U != at.row) bk_vim_jump_add(window, window->cursor);
        at.row = typed - 1U < last ? typed - 1U : last;
        window->cursor = bk_vim_byte_on_letter(window, at);
    }
    if (key == BK_VIM_KEY_ENTER || key == '.' || key == '-') {
        const uint32_t row = bk_vim_place_of(window, window->cursor).row;
        window->cursor = bk_vim_byte_on_letter(
            window, (bk_vim_place){.row = row, .column = bk_vim_first_column(window, row)});
        window->wants_again = true;
    }
    const bool is_top = key == 't' || key == BK_VIM_KEY_ENTER;
    const bool is_middle = key == 'z' || key == '.';
    bk_vim_screen_put(window, is_top      ? BK_VIM_SCREEN_TOP
                              : is_middle ? BK_VIM_SCREEN_MIDDLE
                                          : BK_VIM_SCREEN_BOTTOM);
    BK_ASSERT(window->cursor <= bk_vim_size(window));
    return bk_vim_ended(window, true);
}

static bk_vim_text prefixed_fold(uint32_t key) {
    BK_ASSERT(key != BK_VIM_NOWHERE);
    BK_ASSERT(key != BK_VIM_KEY_NOTHING);
    switch (key) {
    case 'a':
        return BK_VIM_TEXT("fold.toggle");
    case 'c':
        return BK_VIM_TEXT("fold.close");
    case 'o':
        return BK_VIM_TEXT("fold.open");
    case 'R':
        return BK_VIM_TEXT("fold.open_all");
    case 'M':
        return BK_VIM_TEXT("fold.close_all");
    case 'A':
        return BK_VIM_TEXT("fold.toggle_recursive");
    case 'C':
        return BK_VIM_TEXT("fold.close_recursive");
    case 'O':
        return BK_VIM_TEXT("fold.open_recursive");
    default:
        return (bk_vim_text){0};
    }
}

static bool prefixed_z(bk_vim_window *window, uint32_t key) {
    static const uint8_t others[] = "vxXEDjknNirmhlHLse"; // They do nothing here.
    BK_ASSERT(window->pending.op == BK_VIM_OP_NONE);
    if (key == 'f' || key == 'y') return prefixed_start(window, key, BK_VIM_OP_MISSING);
    if (!bk_vim_pending_add(window, key, false)) return false;
    if (key == 't' || key == 'z' || key == 'b' || key == '.' || key == '-' ||
        key == BK_VIM_KEY_ENTER) {
        return prefixed_z_scroll(window, key);
    }
    const bk_vim_text name = prefixed_fold(key);
    if (name.size > 0) return bk_vim_ended(window, bk_vim_ask(window, name, NULL, 0));
    if (key == BK_VIM_KEY_LEFT || key == BK_VIM_KEY_RIGHT) return bk_vim_ended(window, true);
    const bk_vim_text known = {.bytes = others, .size = (uint32_t)sizeof(others) - 1U};
    BK_ASSERT(known.size > 0);
    const bool is_known = key < 0x80U && bk_vim_text_find(known, 0, (uint8_t)key) < known.size;
    return is_known && bk_vim_ended(window, true);
}

static bool prefixed_bracket(bk_vim_window *window, uint32_t key, bool is_close) {
    BK_ASSERT(window->pending.await == BK_VIM_AWAIT_NONE);
    if (!bk_vim_pending_add(window, key, true)) return false;
    if (key == '[' || key == ']') {
        return prefixed_move(window, (bk_vim_move){.motion = BK_VIM_MOTION_SECTION,
                                         .is_forward = is_close,
                                         .is_closing = (key == ']') != is_close});
    }
    const bool is_own = is_close ? key == ')' || key == '}' : key == '(' || key == '{';
    if (is_own || key == 'm' || key == 'M' || key == '*' || key == '/' || key == '#') {
        return prefixed_move(window,
            (bk_vim_move){.motion = BK_VIM_MOTION_BRACKET, .letter = key, .is_forward = is_close});
    }
    if (key == '`' || key == '\'') {
        const bk_vim_target target = bk_vim_mark_next(
            window, is_close, key == '`', bk_vim_count(window));
        return bk_vim_motion_done(window, &target);
    }
    if ((key != 'p' && key != 'P') || window->pending.op != BK_VIM_OP_NONE) return false;
    BK_ASSERT(window->mode <= BK_VIM_VISUAL_BLOCK);
    return prefixed_put(
        window, key, (bk_vim_put_how){.is_before = !is_close || key == 'P', .indents = true});
}

bool bk_vim_prefixed_key(bk_vim_window *window, uint32_t prefix, uint32_t key) {
    BK_ASSERT(window->pending.keys_count > 0);
    if (prefix == 'g') return prefixed_g(window, key);
    if (prefix == 'z') return prefixed_z(window, key);
    if (prefix == '[' || prefix == ']') return prefixed_bracket(window, key, prefix == ']');
    BK_ASSERT(prefix == 'Z');
    if (key != 'Z' && key != 'Q') return false;
    bk_vim_pending_clear(window);
    return bk_vim_ex_run(window, key == 'Z' ? BK_VIM_TEXT("x") : BK_VIM_TEXT("q!"));
}

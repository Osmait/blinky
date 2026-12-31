#define BLK_UNSTABLE
#include "vim/normal.h"
#include "vim/area_keys.h"

#include "base/assert.h"

#include "vim/edits.h"
#include "vim/events.h"
#include "vim/ex.h"
#include "vim/extensions.h"
#include "vim/far_marks.h"
#include "vim/folds.h"
#include "vim/insert.h"
#include "vim/insert_parts.h"
#include "vim/jumps.h"
#include "vim/key.h"
#include "vim/last_line.h"
#include "vim/letters.h"
#include "vim/line.h"
#include "vim/lines.h"
#include "vim/mappings.h"
#include "vim/names.h"
#include "vim/objects.h"
#include "vim/operators.h"
#include "vim/pending.h"
#include "vim/put.h"
#include "vim/regions.h"
#include "vim/registers.h"
#include "vim/repeat.h"
#include "vim/run.h"
#include "vim/scratch.h"
#include "vim/screen.h"
#include "vim/structs.h"
#include "vim/targets.h"
#include "vim/typeahead.h"
#include "vim/visual.h"

#include <stdbool.h>
#include <stddef.h>
#include <stdint.h>

#define COUNT_MAX 99999999U

/// What a part of the commands says of a key.
typedef enum normal_done {
    NORMAL_OTHER, // It is not one of its keys.
    NORMAL_GOOD,
    NORMAL_FAILED,
} normal_done;

static normal_done normal_says(bool is_done) {
    BK_ASSERT(NORMAL_OTHER == 0);
    const normal_done says = is_done ? NORMAL_GOOD : NORMAL_FAILED;
    BK_ASSERT(says != NORMAL_OTHER);
    return says;
}

bool bk_vim_normal_unused(bk_vim_window *window, bool is_typed) {
    BK_ASSERT(window->vim != NULL);
    BK_ASSERT(!window->is_unhandled);
    if (!is_typed || window->pending.keys_count > 0) return false;
    window->is_unhandled = true;
    return true;
}

bool bk_vim_changed(bk_vim_window *window, bool is_done) {
    const bk_vim_blocked *blocked = &window->vim->blocked;
    BK_ASSERT(window->buffer != NULL);
    if (!is_done) return false;
    // It is done again when the clipboard comes.
    if (blocked->number != 0 && blocked->keys_again > 0) return true;
    const bk_vim_repeat area = window->pending.area;
    bk_vim_command_changed(window, window->pending.is_of_area ? &area : NULL);
    BK_ASSERT(window->pending.keys_count == 0);
    return true;
}

bool bk_vim_ended(bk_vim_window *window, bool is_done) {
    BK_ASSERT(window->buffer != NULL);
    if (is_done) bk_vim_pending_clear(window);
    BK_ASSERT(!is_done || window->pending.keys_count == 0);
    return is_done;
}

static bool normal_changes(bk_vim_operator op) {
    BK_ASSERT(op != BK_VIM_OP_NONE);
    BK_ASSERT(op <= BK_VIM_OP_ACTION);
    return op != BK_VIM_OP_YANK && op != BK_VIM_OP_FILTER && op != BK_VIM_OP_MISSING;
}

static bool normal_is_extension(bk_vim_operator op) {
    BK_ASSERT(op != BK_VIM_OP_NONE);
    BK_ASSERT(op <= BK_VIM_OP_ACTION);
    return op == BK_VIM_OP_COMMENT || op == BK_VIM_OP_SURROUND || op == BK_VIM_OP_ACTION;
}

bool bk_vim_operate_pending(bk_vim_window *window, const bk_vim_region *region) {
    const bk_vim_operator op = window->pending.op;
    BK_ASSERT(op != BK_VIM_OP_NONE);
    BK_ASSERT(region->start.row <= region->end.row);
    if (normal_is_extension(op)) return bk_vim_extend_region(window, op, region);
    const bool is_done = bk_vim_operate(
        window, op, region, window->pending.reg, bk_vim_count(window));
    return normal_changes(op) ? bk_vim_changed(window, is_done) : bk_vim_ended(window, is_done);
}

/// After CTRL-O a motion up may go after the last letter of its line, if its column is there. An
/// operator that leaves the cursor where the motion went leaves it there too: `yk`, `gUk` and
/// `ygk`.
static void normal_goes_past(bk_vim_window *window, bk_vim_operator op, uint32_t want) {
    const bk_vim_place at = bk_vim_place_of(window, window->cursor);
    BK_ASSERT(op != BK_VIM_OP_NONE);
    BK_ASSERT(at.row <= bk_vim_row_last(window));
    const bool is_case = op >= BK_VIM_OP_TILDE && op <= BK_VIM_OP_ROT13;
    if (window->insert.one_command == 0 || (op != BK_VIM_OP_YANK && !is_case)) return;
    if (want < bk_vim_columns_in(window, at.row)) return;
    bk_vim_insert_goes_on(window, bk_vim_line_end(window, at.row));
}

bool bk_vim_motion_done(bk_vim_window *window, const bk_vim_target *target) {
    const bk_vim_operator op = window->pending.op;
    BK_ASSERT(target->place.row <= bk_vim_row_last(window));
    BK_ASSERT(window->cursor <= bk_vim_size(window));
    if (op == BK_VIM_OP_NONE) {
        bk_vim_motion_go(window, target);
        return bk_vim_ended(window, true);
    }
    bk_vim_motion_want(window, target);
    if (target->is_jump && !normal_is_extension(op)) bk_vim_jump_add(window, window->cursor);
    const bk_vim_place from = bk_vim_place_of(window, window->cursor);
    const bk_vim_region region = bk_vim_region_to(window, op, from, target);
    const bool is_up = target->wants == BK_VIM_WANTS_OLD && target->place.row < from.row;
    const uint32_t want = window->want;
    const bool is_done = bk_vim_operate_pending(window, &region);
    if (is_done && is_up) normal_goes_past(window, op, want);
    return is_done;
}

/// Goes, or the operator does its work.
static bool normal_move(bk_vim_window *window, const bk_vim_move *move) {
    bk_vim_target target = {0};
    BK_ASSERT(move->motion != BK_VIM_MOTION_NONE);
    BK_ASSERT(move->op == window->pending.op);
    if (!bk_vim_motion_find(window, move, &target)) return false;
    if (!bk_vim_motion_done(window, &target)) return false;
    if (!target.is_short) return true;
    // The motion fails, but the cursor stays where it got.
    bk_vim_ring(window);
    if (!bk_vim_type_is_quiet(window->vim)) bk_vim_type_drop(window->vim);
    bk_vim_area_fails(window);
    return true;
}

static bool normal_motion(bk_vim_window *window, bk_vim_motion motion) {
    const bk_vim_move move = {
        .motion = motion, .op = window->pending.op, .count = bk_vim_count_typed(window)};
    BK_ASSERT(motion != BK_VIM_MOTION_NONE);
    if (!normal_move(window, &move)) return false;
    // After CTRL-O at the end of a line the insert goes on here, also if it has only one letter.
    if (motion == BK_VIM_MOTION_LINE_START || motion == BK_VIM_MOTION_FIRST_LETTER) {
        window->insert.one_command_at_end = false;
    }
    BK_ASSERT(window->cursor <= bk_vim_size(window));
    return true;
}

bool bk_vim_operate_lines(bk_vim_window *window, bk_vim_operator op, uint32_t count) {
    const bk_vim_place from = bk_vim_place_of(window, window->cursor);
    bk_vim_fold lines = {0};
    BK_ASSERT(count > 0);
    if (!bk_vim_fold_lines(window, count, &lines) && op != BK_VIM_OP_FORMAT) return false;
    const uint32_t row = lines.last;
    const uint32_t want = bk_vim_want(window);
    const uint32_t force = window->pending.force;
    const bool is_chars = force != 0 && force != 'V';
    uint32_t column = bk_vim_row_column(window, row, want);
    if ((op == BK_VIM_OP_DELETE && !is_chars) || op == BK_VIM_OP_LEFT || op == BK_VIM_OP_RIGHT) {
        column = bk_vim_line_column(window, row, want);
    } else if (op != BK_VIM_OP_YANK) {
        column = bk_vim_first_column(window, row);
    }
    BK_ASSERT(row >= from.row);
    const bk_vim_target target = {
        .place = {.row = row, .column = column}, .reach = BK_VIM_BY_LINES};
    const bk_vim_region region = bk_vim_region_to(window, op, from, &target);
    return bk_vim_operate(window, op, &region, window->pending.reg, bk_vim_count(window));
}

/// `dd`, `g~~`, `gcc`.
static bool normal_doubled(bk_vim_window *window, bk_vim_operator op) {
    const uint32_t count = bk_vim_count(window);
    BK_ASSERT(op == window->pending.op);
    BK_ASSERT(count > 0);
    if (normal_is_extension(op)) return bk_vim_extend_lines(window, op, count);
    const bool is_done = bk_vim_operate_lines(window, op, count);
    return normal_changes(op) ? bk_vim_changed(window, is_done) : bk_vim_ended(window, is_done);
}

/// The next key says what it is.
static bool normal_await(bk_vim_window *window, uint32_t key, bk_vim_await await, bool repeats) {
    BK_ASSERT(window->pending.await == BK_VIM_AWAIT_NONE);
    BK_ASSERT(await != BK_VIM_AWAIT_NONE);
    if (!bk_vim_pending_add(window, key, repeats)) return false;
    window->pending.await = await;
    window->pending.prefix = key;
    return true;
}

/// The keys that need one more, in all of the modes.
static normal_done normal_prefix(bk_vim_window *window, uint32_t key) {
    BK_ASSERT(window->pending.await == BK_VIM_AWAIT_NONE);
    BK_ASSERT(window->mode <= BK_VIM_VISUAL_BLOCK);
    switch (key) {
    case 'f':
    case 't':
    case 'F':
    case 'T':
    case '\'':
    case '`':
        return normal_says(bk_vim_await_letter(window, key));
    case 'g':
        return normal_says(normal_await(window, key, BK_VIM_AWAIT_G, true));
    case '[':
    case ']':
        return normal_says(normal_await(window, key, BK_VIM_AWAIT_BRACKET, true));
    default:
        break;
    }
    if (window->pending.op != BK_VIM_OP_NONE) return NORMAL_OTHER;
    if (key == 'm' || key == 'r') return normal_says(bk_vim_await_letter(window, key));
    if (key == 'z') return normal_says(normal_await(window, key, BK_VIM_AWAIT_Z, true));
    return NORMAL_OTHER;
}

/// `&`: the last substitution again, in as many lines as the count.
static bool normal_substitute(bk_vim_window *window, uint32_t count) {
    BK_ASSERT(window->mode == BK_VIM_NORMAL);
    const bool is_typed = window->vim->is_key_typed;
    if (count < 2) return bk_vim_ex_type(window, BK_VIM_TEXT("s"), is_typed);
    bk_vim_build build = bk_vim_build_open(&window->vim->scratch);
    bk_vim_build_add(&build, BK_VIM_TEXT(".,.+"));
    bk_vim_build_number(&build, count - 1U, 10);
    bk_vim_build_add(&build, BK_VIM_TEXT("s"));
    BK_ASSERT(bk_vim_build_text(&build).size <= 15U);
    return bk_vim_ex_type(window, bk_vim_build_text(&build), is_typed);
}

/// Opens the line of a command, with the lines of the count, or the one of a search.
static void normal_open_line(bk_vim_window *window, uint32_t key) {
    const uint32_t typed = bk_vim_count_typed(window);
    const uint32_t count = bk_vim_count(window);
    BK_ASSERT(key == ':' || key == '/' || key == '?');
    BK_ASSERT(count > 0);
    bk_vim_build build = bk_vim_build_open(&window->vim->scratch);
    if (key == ':' && typed > 0 && window->pending.op == BK_VIM_OP_NONE) {
        // `:j` with one line is not as with a range that has only that one.
        bk_vim_build_add(&build, typed > 1 ? BK_VIM_TEXT(".,.+") : BK_VIM_TEXT("."));
        if (typed > 1) bk_vim_build_number(&build, typed - 1U, 10);
    }
    bk_vim_line_open(window, key, bk_vim_build_text(&build), count);
}

/// While an operator waits.
static bool normal_operator_key(bk_vim_window *window, uint32_t key) {
    bk_vim_pending *pending = &window->pending;
    const bk_vim_operator op = pending->op;
    BK_ASSERT(op != BK_VIM_OP_NONE);
    if (bk_vim_map_is_forgotten(&window->vim->mappings, BK_VIM_MAP_OPERATOR, key)) return false;
    // `gww` has no form of its own in Vim: it is `gw` up to the next word, and `3gww` three words.
    if (key == pending->op_key && key != 'w') {
        return bk_vim_pending_add(window, key, true) && normal_doubled(window, op);
    }
    if (key == 'v' || key == 'V' || key == BK_VIM_CTRL('v')) {
        pending->force = key;
        return bk_vim_pending_add(window, key, true);
    }
    if (key == 'i' || key == 'a') return normal_await(window, key, BK_VIM_AWAIT_OBJECT, true);
    const normal_done done = normal_prefix(window, key);
    if (done != NORMAL_OTHER) return done == NORMAL_GOOD;
    if (key == ':' || key == '/' || key == '?') {
        if (!bk_vim_pending_add(window, key, true)) return false;
        normal_open_line(window, key);
        return true;
    }
    if (key == BK_VIM_KEY_ESCAPE || key == BK_VIM_CTRL('c') || key == BK_VIM_CTRL('[')) {
        return bk_vim_ended(window, true);
    }
    const bk_vim_motion motion = bk_vim_motion_of(key);
    if (motion == BK_VIM_MOTION_NONE) return false;
    BK_ASSERT(pending->op == op);
    return bk_vim_pending_add(window, key, true) && normal_motion(window, motion);
}

static bool normal_start_operator(bk_vim_window *window, uint32_t key, bk_vim_operator op) {
    BK_ASSERT(window->pending.op == BK_VIM_OP_NONE);
    BK_ASSERT(op != BK_VIM_OP_NONE);
    if (!bk_vim_pending_add(window, key, true)) return false;
    bk_vim_pending_operator(window, op, key);
    return true;
}

/// `x`, `X`, `D`, `C`, `s`: an operator with its motion.
static bool normal_short(bk_vim_window *window, uint32_t key) {
    bk_vim_move move = {
        .motion = BK_VIM_MOTION_RIGHT, .op = BK_VIM_OP_DELETE, .count = bk_vim_count_typed(window)};
    if (key == 'X') move.motion = BK_VIM_MOTION_LEFT;
    if (key == 'D' || key == 'C') move.motion = BK_VIM_MOTION_LINE_END;
    if (key == 'C' || key == 's') move.op = BK_VIM_OP_CHANGE;
    const bk_vim_place from = bk_vim_place_of(window, window->cursor);
    bk_vim_target target = {.place = from};
    const bool is_empty = key == 's' && bk_vim_line_size(window, from.row) == 0;
    BK_ASSERT(window->pending.op == BK_VIM_OP_NONE);
    if (!is_empty && !bk_vim_motion_find(window, &move, &target)) return false;
    const bk_vim_region region = bk_vim_region_to(window, move.op, from, &target);
    BK_ASSERT(region.start.row <= region.end.row);
    return bk_vim_changed(window,
        bk_vim_operate(window, move.op, &region, window->pending.reg, bk_vim_count(window)));
}

/// `i`, `a`, `I`, `A`, `o`, `O` and `R`.
static bool normal_insert(bk_vim_window *window, uint32_t key) {
    const uint32_t count = bk_vim_count(window);
    const bk_vim_place at = bk_vim_place_of(window, window->cursor);
    const uint32_t start = window->cursor - at.column;
    BK_ASSERT(window->mode == BK_VIM_NORMAL);
    BK_ASSERT(count > 0);
    // With a count, the first cursor key that goes to another line goes by the column of now.
    const uint32_t want = count > 1 ? bk_vim_want(window) : BK_VIM_NOWHERE;
    // Vim takes note of the cursor for undo after it moved.
    if (key == 'a') {
        window->cursor = start + bk_vim_letter_after(window, at);
    } else if (key == 'I') {
        window->cursor = start + bk_vim_first_letter(window, at.row);
    } else if (key == 'A') {
        window->cursor = bk_vim_line_end(window, at.row);
    }
    bk_vim_change_begin(window);
    if (key == 'o' || key == 'O') {
        const bk_vim_fold fold = bk_vim_fold_of(window, at.row);
        const uint32_t row = key == 'o' ? fold.last : fold.first;
        if (row != at.row) window->cursor = bk_vim_line_start(window, row);
        const bool is_open = bk_vim_insert_open_line(window, key == 'o', count);
        if (is_open) window->insert.count_want = want;
        if (!is_open) bk_vim_change_end(window);
        return bk_vim_changed(window, is_open);
    }
    const bk_vim_insert_kind kind = key == 'A' ? BK_VIM_INSERT_END : BK_VIM_INSERT_PLAIN;
    const bool is_open = bk_vim_insert_open(window, kind, count, key == 'R');
    if (is_open) window->insert.count_want = want;
    if (!is_open) bk_vim_change_end(window);
    return bk_vim_changed(window, is_open);
}

static normal_done normal_operator(bk_vim_window *window, uint32_t key) {
    static const struct {
        uint32_t key;
        bk_vim_operator op;
    } operators[] = {{'d', BK_VIM_OP_DELETE}, {'c', BK_VIM_OP_CHANGE}, {'y', BK_VIM_OP_YANK},
        {'<', BK_VIM_OP_LEFT}, {'>', BK_VIM_OP_RIGHT}, {'=', BK_VIM_OP_FORMAT},
        {'!', BK_VIM_OP_FILTER}};
    BK_ASSERT(window->pending.op == BK_VIM_OP_NONE);
    for (uint32_t index = 0; index < sizeof(operators) / sizeof(operators[0]); index += 1) {
        if (operators[index].key != key) continue;
        return normal_says(normal_start_operator(window, key, operators[index].op));
    }
    if (key == '~' && window->vim->options.tilde_operator) {
        return normal_says(normal_start_operator(window, key, BK_VIM_OP_TILDE));
    }
    BK_ASSERT(window->pending.op == BK_VIM_OP_NONE);
    return NORMAL_OTHER;
}

static bool normal_is_change(uint32_t key) {
    static const uint32_t keys[] = {'x', 'X', 'D', 'C', 's', 'S', 'Y', 'p', 'P', 'J', '~', 'i', 'a',
        'I', 'A', 'o', 'O', 'R', BK_VIM_KEY_DELETE, BK_VIM_KEY_INSERT, BK_VIM_CTRL('a'),
        BK_VIM_CTRL('x')};
    BK_ASSERT(key != BK_VIM_NOWHERE);
    BK_ASSERT(key != BK_VIM_KEY_NOTHING);
    for (uint32_t index = 0; index < sizeof(keys) / sizeof(keys[0]); index += 1) {
        if (keys[index] == key) return true;
    }
    return false;
}

/// The keys that change the text at once, and the ones that start an operator.
static normal_done normal_change(bk_vim_window *window, uint32_t key) {
    const normal_done done = normal_operator(window, key);
    if (done != NORMAL_OTHER || !normal_is_change(key)) return done;
    // With a count, `.` would take a digit away with Delete. It is the same command as `x`.
    const uint32_t again = key == BK_VIM_KEY_DELETE ? 'x' : key;
    if (!bk_vim_pending_add(window, again, true)) return NORMAL_FAILED;
    const uint32_t count = bk_vim_count(window);
    BK_ASSERT(count > 0);
    const bk_vim_put_how how = {
        .reg = window->pending.reg, .count = count, .is_before = key == 'P'};
    bool is_done = false;
    switch (key) {
    case 'Y':
        is_done = bk_vim_operate_lines(window, BK_VIM_OP_YANK, count);
        return normal_says(bk_vim_ended(window, is_done));
    case 'S':
        is_done = bk_vim_operate_lines(window, BK_VIM_OP_CHANGE, count);
        break;
    case 'p':
    case 'P':
        is_done = bk_vim_put(window, &how);
        // `.` is this one also if the register is empty.
        if (!is_done && !window->vim->scratch.is_full) bk_vim_command_changed(window, NULL);
        break;
    case 'J':
        is_done = bk_vim_join_here(window, true);
        break;
    case '~':
        is_done = bk_vim_tilde(window, count);
        break;
    case BK_VIM_CTRL('a'):
    case BK_VIM_CTRL('x'):
        is_done = bk_vim_add(window, key == BK_VIM_CTRL('a') ? (int64_t)count : -(int64_t)count);
        // `.` is this one also if there was no number.
        if (!is_done && !window->vim->scratch.is_full) bk_vim_command_changed(window, NULL);
        break;
    case 'x':
    case 'X':
    case 'D':
    case 'C':
    case 's':
    case BK_VIM_KEY_DELETE:
        return normal_says(normal_short(window, key));
    default:
        return normal_says(normal_insert(window, key));
    }
    return normal_says(bk_vim_changed(window, is_done));
}

bool bk_vim_key_is_scroll(uint32_t key) {
    static const uint32_t keys[] = {BK_VIM_CTRL('e'), BK_VIM_CTRL('y'), BK_VIM_CTRL('d'),
        BK_VIM_CTRL('u'), BK_VIM_CTRL('f'), BK_VIM_CTRL('b'), BK_VIM_KEY_PAGE_DOWN,
        BK_VIM_KEY_PAGE_UP, (uint32_t)BK_VIM_KEY_PAGE_DOWN | BK_VIM_SHIFT,
        (uint32_t)BK_VIM_KEY_PAGE_UP | BK_VIM_SHIFT, (uint32_t)BK_VIM_KEY_DOWN | BK_VIM_SHIFT,
        (uint32_t)BK_VIM_KEY_UP | BK_VIM_SHIFT};
    BK_ASSERT(key != BK_VIM_NOWHERE);
    for (uint32_t index = 0; index < sizeof(keys) / sizeof(keys[0]); index += 1) {
        BK_ASSERT(keys[index] != 0);
        if (keys[index] == key) return true;
    }
    return false;
}

bool bk_vim_scroll_key(bk_vim_window *window, uint32_t key, bool *is_done) {
    const uint32_t typed = bk_vim_count_typed(window);
    const uint32_t count = bk_vim_count(window);
    BK_ASSERT(window->pending.op == BK_VIM_OP_NONE);
    BK_ASSERT(count > 0);
    switch (key) {
    case BK_VIM_CTRL('e'):
        *is_done = bk_vim_screen_lines(window, count, true);
        break;
    case BK_VIM_CTRL('y'):
        *is_done = bk_vim_screen_lines(window, count, false);
        break;
    case BK_VIM_CTRL('d'):
        *is_done = bk_vim_screen_page(window, typed, true, true);
        break;
    case BK_VIM_CTRL('u'):
        *is_done = bk_vim_screen_page(window, typed, false, true);
        break;
    case BK_VIM_CTRL('f'):
    case BK_VIM_KEY_PAGE_DOWN:
    case (uint32_t)BK_VIM_KEY_DOWN | BK_VIM_SHIFT:
    case (uint32_t)BK_VIM_KEY_PAGE_DOWN | BK_VIM_SHIFT:
        *is_done = bk_vim_screen_page(window, count, true, false);
        break;
    case BK_VIM_CTRL('b'):
    case BK_VIM_KEY_PAGE_UP:
    case (uint32_t)BK_VIM_KEY_UP | BK_VIM_SHIFT:
    case (uint32_t)BK_VIM_KEY_PAGE_UP | BK_VIM_SHIFT:
        *is_done = bk_vim_screen_page(window, count, false, false);
        break;
    default:
        return false;
    }
    *is_done = bk_vim_ended(window, *is_done);
    return true;
}

/// CTRL-G.
static bool normal_say_where(bk_vim_window *window) {
    const bk_vim_place at = bk_vim_place_of(window, window->cursor);
    const uint64_t rows = bk_vim_rows(window);
    BK_ASSERT(at.row < rows);
    BK_ASSERT(rows > 0);
    bk_vim_build build = bk_vim_build_open(&window->vim->scratch);
    bk_vim_build_add(&build, BK_VIM_TEXT("line "));
    bk_vim_build_number(&build, at.row + 1U, 10);
    bk_vim_build_add(&build, BK_VIM_TEXT(" of "));
    bk_vim_build_number(&build, rows, 10);
    bk_vim_build_add(&build, BK_VIM_TEXT(" --"));
    bk_vim_build_number(&build, (at.row + 1U) * (uint64_t)100U / rows, 10);
    bk_vim_build_add(&build, BK_VIM_TEXT("%-- col "));
    bk_vim_build_number(&build, at.column + 1U, 10);
    bk_vim_say(window, BK_VIM_SAYS, bk_vim_build_text(&build));
    return true;
}

/// What changes nothing by itself, or does another command.
static normal_done normal_command(bk_vim_window *window, uint32_t key) {
    const uint32_t count = bk_vim_count(window);
    const uint32_t typed = bk_vim_count_typed(window);
    const uint32_t reg = window->pending.reg;
    BK_ASSERT(count > 0);
    BK_ASSERT(window->pending.op == BK_VIM_OP_NONE);
    bool is_done = true;
    switch (key) {
    case 'u':
        is_done = bk_vim_undo(window, count, false, true);
        break;
    case 'U':
        is_done = bk_vim_last_line_back(window);
        break;
    case BK_VIM_CTRL('r'):
        is_done = bk_vim_undo(window, count, true, true);
        break;
    case 'v':
        bk_vim_visual_start(window, BK_VIM_VISUAL, typed);
        break;
    case 'V':
        bk_vim_visual_start(window, BK_VIM_VISUAL_LINE, typed);
        break;
    case BK_VIM_CTRL('v'):
    case BK_VIM_CTRL('q'):
        bk_vim_visual_start(window, BK_VIM_VISUAL_BLOCK, typed);
        break;
    case BK_VIM_CTRL('o'):
        is_done = bk_vim_jump_go(window, count, true);
        break;
    case BK_VIM_CTRL('i'):
    case BK_VIM_KEY_TAB:
        is_done = bk_vim_jump_go(window, count, false);
        break;
    case BK_VIM_CTRL('g'):
        is_done = normal_say_where(window);
        break;
    case 'K':
        is_done = bk_vim_ask(window, BK_VIM_TEXT("hover"), NULL, 0);
        break;
    case '.':
        bk_vim_pending_clear(window);
        return normal_says(bk_vim_repeat_again(window, typed, reg));
    case '&':
        bk_vim_pending_clear(window);
        return normal_says(normal_substitute(window, typed));
    case ':':
    case '/':
    case '?':
        normal_open_line(window, key);
        bk_vim_pending_clear(window);
        return NORMAL_GOOD;
    default:
        return NORMAL_OTHER;
    }
    return normal_says(bk_vim_ended(window, is_done));
}

/// The keys of Normal and Visual mode that need one more, and the `q` that ends a macro.
static normal_done normal_own_prefix(bk_vim_window *window, uint32_t key) {
    BK_ASSERT(window->mode == BK_VIM_NORMAL || bk_vim_is_visual(window->mode));
    BK_ASSERT(window->pending.op == BK_VIM_OP_NONE);
    if (key == 'q' && window->vim->recording != 0) {
        return normal_says(bk_vim_ended(window, bk_vim_macro_end(window)));
    }
    if (key == 'q' || key == '@') return normal_says(bk_vim_await_letter(window, key));
    if (key == 'Z') return normal_says(normal_await(window, key, BK_VIM_AWAIT_BIG_Z, true));
    if (key == BK_VIM_CTRL('w')) {
        return normal_says(normal_await(window, key, BK_VIM_AWAIT_WINDOW, false));
    }
    return NORMAL_OTHER;
}

/// A key without an operator before.
static bool normal_plain_key(bk_vim_window *window, uint32_t key, bool is_typed) {
    const bool is_visual = bk_vim_is_visual(window->mode);
    const uint32_t mode = is_visual ? BK_VIM_MAP_VISUAL : BK_VIM_MAP_NORMAL;
    BK_ASSERT(window->pending.op == BK_VIM_OP_NONE);
    if (bk_vim_map_is_forgotten(&window->vim->mappings, mode, key)) {
        return bk_vim_normal_unused(window, is_typed);
    }
    const bk_vim_motion motion = bk_vim_motion_of(key);
    if (motion != BK_VIM_MOTION_NONE) {
        return bk_vim_pending_add(window, key, true) && normal_motion(window, motion);
    }
    normal_done done = normal_prefix(window, key);
    if (done == NORMAL_OTHER) done = normal_own_prefix(window, key);
    if (is_visual) {
        if (done != NORMAL_OTHER) return done == NORMAL_GOOD;
        if (key == 'i' || key == 'a') return normal_await(window, key, BK_VIM_AWAIT_OBJECT, true);
        return bk_vim_visual_key(window, key, is_typed);
    }
    BK_ASSERT(window->mode == BK_VIM_NORMAL);
    if (done == NORMAL_OTHER) done = normal_change(window, key);
    if (done == NORMAL_OTHER) done = normal_command(window, key);
    if (done != NORMAL_OTHER) return done == NORMAL_GOOD;
    bool is_done = false;
    if (bk_vim_scroll_key(window, key, &is_done)) return is_done;
    if (key == BK_VIM_KEY_ESCAPE || key == BK_VIM_CTRL('c') || key == BK_VIM_CTRL('[')) {
        const bool is_alone = window->pending.keys_count == 0;
        if (is_alone && key == BK_VIM_KEY_ESCAPE) bk_vim_ring(window);
        return bk_vim_ended(window, true);
    }
    return !bk_vim_key_is_letter(key) && bk_vim_normal_unused(window, is_typed);
}

/// The letter of a key that is an argument: Tab is one, and so is a letter with Control.
static uint32_t normal_letter(uint32_t key) {
    const uint32_t code = bk_vim_key_code(key);
    BK_ASSERT(key != BK_VIM_NOWHERE);
    BK_ASSERT(code <= BK_VIM_CODE_MASK);
    if (bk_vim_key_is_letter(key)) return key;
    if (key == BK_VIM_KEY_TAB) return '\t';
    if ((key & BK_VIM_MODIFIERS) == BK_VIM_CONTROL && bk_vim_is_alpha(code)) {
        return bk_vim_lower(code) - 'a' + 1U;
    }
    return BK_VIM_NOWHERE;
}

/// `f`, `t`, `F`, `T` and `r`, when their letter is known.
static bool normal_with_letter(bk_vim_window *window, const bk_vim_letter *letter) {
    const uint32_t command = window->pending.letter_for;
    BK_ASSERT(letter->size > 0);
    BK_ASSERT(window->mode <= BK_VIM_VISUAL_BLOCK);
    if (command == 'r') {
        BK_ASSERT(window->pending.op == BK_VIM_OP_NONE);
        if (bk_vim_is_visual(window->mode)) return bk_vim_visual_replace(window, letter);
        const uint32_t count = bk_vim_count(window);
        return bk_vim_changed(window, bk_vim_replace_letters(window, letter, count));
    }
    const bk_vim_move move = {.motion = BK_VIM_MOTION_FIND,
        .op = window->pending.op,
        .count = bk_vim_count_typed(window),
        .command = command,
        .letter = letter->point,
        .whole = letter};
    return normal_move(window, &move);
}

/// The keys after `r` and CTRL-V make a letter as in Insert mode.
static bool normal_literal(bk_vim_window *window, uint32_t key) {
    bk_vim_pending *pending = &window->pending;
    bk_vim_literal made = {0};
    BK_ASSERT(pending->is_literal);
    if (!bk_vim_literal_key(&window->insert, key, &made)) {
        pending->await = BK_VIM_AWAIT_LETTER;
        return bk_vim_pending_add(window, key, false);
    }
    pending->is_literal = false;
    if (made.code == BK_VIM_NOWHERE) return false;
    const bool is_letter = made.code < BK_VIM_KEY_FIRST &&
                           (made.code < 0xD800U || made.code > 0xDFFFU);
    const uint32_t code = is_letter ? made.code : 0xFFFDU;
    // `.` types the letter, and not its number. One of control needs CTRL-V also then.
    const bool is_control = code < ' ' || code == 0x7FU;
    if (is_control && !bk_vim_pending_add(window, BK_VIM_CTRL('v'), true)) return false;
    if (!bk_vim_pending_add(window, code, true)) return false;
    const bk_vim_letter letter = bk_vim_letter_of(code == '\n' ? 0U : code);
    if (!normal_with_letter(window, &letter)) return false;
    BK_ASSERT(window->pending.keys_count == 0);
    return made.rest == BK_VIM_NOWHERE || bk_vim_stuff(window->vim, &made.rest, 1, false);
}

/// The two letters after CTRL-K, that would be another one: nobody has that table.
static bool normal_digraph(bk_vim_window *window, uint32_t key) {
    bk_vim_pending *pending = &window->pending;
    BK_ASSERT(pending->letters_missing > 0);
    pending->letters_missing -= 1U;
    if (pending->letters_missing > 0) {
        pending->await = BK_VIM_AWAIT_LETTER;
        return bk_vim_pending_add(window, key, false);
    }
    bk_vim_fail(window, BK_VIM_TEXT("CTRL-K is not here"), (bk_vim_text){0});
    BK_ASSERT(pending->await == BK_VIM_AWAIT_NONE);
    return false;
}

/// CTRL-V before the letter of `r`, or CTRL-K, also before the one of `f`.
static bool normal_letter_prefix(bk_vim_window *window, uint32_t key) {
    bk_vim_pending *pending = &window->pending;
    BK_ASSERT(pending->await == BK_VIM_AWAIT_NONE);
    BK_ASSERT(!pending->is_literal);
    pending->await = BK_VIM_AWAIT_LETTER;
    if (key == BK_VIM_CTRL('k')) {
        pending->letters_missing = 2;
    } else {
        pending->is_literal = true;
        bk_vim_literal_open(&window->insert);
    }
    return bk_vim_pending_add(window, key, false);
}

/// The letter of `f`, `t`, `F`, `T` or `r`. One of several code points comes in as many keys, and
/// the command waits for all the ones that are there.
static bool normal_letter_text(bk_vim_window *window, uint32_t key) {
    bk_vim_pending *pending = &window->pending;
    const uint32_t command = pending->letter_for;
    const bool is_enter = key == BK_VIM_KEY_ENTER || key == BK_VIM_CTRL('m');
    const uint32_t point = is_enter && command == 'r' ? (uint32_t)'\n' : normal_letter(key);
    if (!bk_vim_pending_add(window, key, true) || point == BK_VIM_NOWHERE) return false;
    const bool is_added = bk_vim_letter_add(&pending->letter, point);
    BK_ASSERT(is_added); // Somebody looked at it before, or it is the first one.
    const bk_vim_letter letter = pending->letter;
    const uint32_t next = bk_vim_run_next(window->vim);
    bk_vim_letter longer = letter;
    if (bk_vim_key_is_letter(next) && bk_vim_letter_add(&longer, next)) {
        pending->await = BK_VIM_AWAIT_LETTER;
        return true;
    }
    const bool is_tab = command == 'r' && point == '\t' && window->mode == BK_VIM_NORMAL;
    if (is_tab && bk_vim_replace_has_tabs(window)) {
        return bk_vim_ended(window, bk_vim_replace_with_tabs(window, bk_vim_count(window)));
    }
    return normal_with_letter(window, &letter);
}

/// The letter of `f`, a mark, `r`, `m`, `q` or `@`.
static bool normal_letter_key(bk_vim_window *window, uint32_t key) {
    const uint32_t command = window->pending.letter_for;
    const uint32_t count = bk_vim_count(window);
    if (window->pending.is_literal) return normal_literal(window, key);
    if (key == BK_VIM_KEY_ESCAPE || key == BK_VIM_CTRL('c')) return bk_vim_ended(window, true);
    if (window->pending.letters_missing > 0) return normal_digraph(window, key);
    if (command == 'f' || command == 't' || command == 'F' || command == 'T' || command == 'r') {
        const bool is_literal = key == BK_VIM_CTRL('v') || key == BK_VIM_CTRL('q');
        if (key == BK_VIM_CTRL('k') || (is_literal && command == 'r')) {
            return normal_letter_prefix(window, key);
        }
        return normal_letter_text(window, key);
    }
    if (!bk_vim_key_is_letter(key)) return false;
    if (command == '\'' || command == '`') {
        const bk_vim_move move = {.op = window->pending.op,
            .count = bk_vim_count_typed(window),
            .command = command,
            .motion = command == '`' ? BK_VIM_MOTION_MARK : BK_VIM_MOTION_MARK_LINE,
            .letter = key};
        bk_vim_target target = {0};
        if (!bk_vim_pending_add(window, key, true)) return false;
        if (bk_vim_far_is(key) && bk_vim_letter_mark(window, key) == BK_VIM_NOWHERE) {
            return bk_vim_far_go(window, key, command == '\'');
        }
        if (!bk_vim_motion_find(window, &move, &target)) return false;
        if (window->pending.prefix == 'g') {
            target.is_jump = false;
            target.is_big = false;
        }
        return bk_vim_motion_done(window, &target);
    }
    if (command == 'm') {
        return bk_vim_ended(window, bk_vim_letter_mark_set(window, key, window->cursor));
    }
    if (command == 'q') return bk_vim_ended(window, bk_vim_macro_start(window, key));
    BK_ASSERT(command == '@');
    BK_ASSERT(window->pending.op == BK_VIM_OP_NONE);
    bk_vim_pending_clear(window);
    return bk_vim_macro_type(window, key, count);
}

/// The letter after `i` or `a`.
static bool normal_object_key(bk_vim_window *window, uint32_t key, bool is_around) {
    const uint32_t count = bk_vim_count(window);
    BK_ASSERT(window->pending.await == BK_VIM_AWAIT_NONE);
    if (!bk_vim_pending_add(window, key, true)) return false;
    if (!bk_vim_key_is_letter(key)) return false;
    if (bk_vim_is_visual(window->mode)) {
        return bk_vim_ended(window, bk_vim_object_extend(window, key, is_around, count));
    }
    bk_vim_region found = {0};
    if (!bk_vim_object_find(window, key, is_around, count, &found)) return false;
    // It goes through the same rules as a motion, but for the ones of tags.
    const bk_vim_target target = {.place = found.end,
        .reach = found.kind == BK_VIM_LINES ? BK_VIM_BY_LINES
                 : found.is_inclusive       ? BK_VIM_INCLUSIVE
                                            : BK_VIM_EXCLUSIVE,
        .is_exact = key == 't'};
    const bk_vim_operator op = window->pending.op;
    BK_ASSERT(op != BK_VIM_OP_NONE);
    const bk_vim_region region = bk_vim_region_to(window, op, found.start, &target);
    return bk_vim_operate_pending(window, &region);
}

/// The key that the one before waited for.
static bool normal_awaited(bk_vim_window *window, uint32_t key) {
    bk_vim_pending *pending = &window->pending;
    const bk_vim_await await = pending->await;
    const uint32_t prefix = pending->prefix;
    BK_ASSERT(await != BK_VIM_AWAIT_NONE);
    pending->await = BK_VIM_AWAIT_NONE;
    if (await != BK_VIM_AWAIT_LETTER) pending->prefix = 0;
    switch (await) {
    case BK_VIM_AWAIT_REGISTER:
        if (!bk_vim_key_is_letter(key) || !bk_vim_register_is_name(key)) return false;
        pending->reg = key;
        bk_vim_count_keep(window);
        return bk_vim_pending_add(window, key, false);
    case BK_VIM_AWAIT_LETTER:
        if (pending->letter_for == 0) return bk_vim_extend_letter(window, key);
        return normal_letter_key(window, key);
    case BK_VIM_AWAIT_OBJECT:
        return normal_object_key(window, key, prefix == 'a');
    case BK_VIM_AWAIT_SURROUND_OLD:
    case BK_VIM_AWAIT_SURROUND_NEW:
        pending->await = await; // It says which one the letter is.
        return bk_vim_extend_letter(window, key);
    case BK_VIM_AWAIT_WINDOW: // They are of the app. `<C-w>gf` has one more, and so has a count.
        if (key == 'f' || key == 'F' || (key == BK_VIM_CTRL('f') && prefix != 'g')) {
            return bk_vim_name_open(
                window, prefix == 'g' ? BK_VIM_TEXT("tabedit") : BK_VIM_TEXT("split"), key == 'F');
        }
        if (prefix == 'g' || (key != 'g' && !bk_vim_is_digit(key))) {
            return bk_vim_ended(window, true);
        }
        return normal_await(window, key, BK_VIM_AWAIT_WINDOW, false);
    case BK_VIM_AWAIT_Z: // `z10<CR>` is how many rows the window has, which is of the app.
        if (bk_vim_is_digit(key)) {
            pending->await = await;
            pending->prefix = '0';
            return true;
        }
        if (prefix == '0') return key == BK_VIM_KEY_ENTER && bk_vim_ended(window, true);
        break;
    case BK_VIM_AWAIT_NONE:
    case BK_VIM_AWAIT_G:
    case BK_VIM_AWAIT_BIG_Z:
    case BK_VIM_AWAIT_BRACKET:
        break;
    }
    BK_ASSERT(prefix != 0);
    return bk_vim_prefixed_key(window, prefix, key);
}

static bool normal_is_count(const bk_vim_pending *pending, uint32_t key) {
    const uint32_t count = pending->count;
    BK_ASSERT(count <= COUNT_MAX);
    BK_ASSERT(pending->await == BK_VIM_AWAIT_NONE);
    return (key >= '1' && key <= '9') || (key == '0' && count != 0);
}

bool bk_vim_normal_key(bk_vim_window *window, uint32_t key, bool is_typed) {
    bk_vim_pending *pending = &window->pending;
    const bool is_first = pending->await == BK_VIM_AWAIT_NONE && pending->op == BK_VIM_OP_NONE;
    BK_ASSERT(window->mode <= BK_VIM_VISUAL_BLOCK);
    if (!is_first || (key != ';' && key != ',')) window->is_finding = false;
    if (window->message_stays || pending->keys_count == 0) bk_vim_message_pass(window);
    const uint32_t letter_for = pending->letter_for;
    window->is_peeking = pending->await == BK_VIM_AWAIT_LETTER &&
                         (letter_for == 'f' || letter_for == 'F' || letter_for == 't' ||
                             letter_for == 'T' || letter_for == 'r');
    if (is_first && pending->keys_count == 0) window->command_want = bk_vim_want(window);
    if (pending->await != BK_VIM_AWAIT_NONE) return normal_awaited(window, key);
    if (normal_is_count(pending, key)) {
        const uint64_t count = ((uint64_t)pending->count * 10U) + (key - '0');
        pending->count = count < COUNT_MAX ? (uint32_t)count : COUNT_MAX;
        return bk_vim_pending_add(window, key, false);
    }
    if (key == BK_VIM_KEY_DELETE && pending->count != 0) { // The last digit goes away.
        BK_ASSERT(pending->keys_count > 0);
        pending->count /= 10U;
        pending->keys_count -= 1;
        return true;
    }
    if (key == '"' && pending->op == BK_VIM_OP_NONE) {
        return normal_await(window, key, BK_VIM_AWAIT_REGISTER, false);
    }
    if (bk_vim_key_is_plug(key)) return bk_vim_plug_key(window, key);
    if (pending->op != BK_VIM_OP_NONE) return normal_operator_key(window, key);
    BK_ASSERT(is_first);
    return normal_plain_key(window, key, is_typed);
}

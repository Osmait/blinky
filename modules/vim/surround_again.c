// `ds` and `cs` as `surround.vim` does them, step by step with the commands of Vim: what it leaves
// in the registers, in the marks and in the text around comes from them.
#define BLK_UNSTABLE
#include "base/assert.h"

#include "vim/edits.h"
#include "vim/insert.h"
#include "vim/letters.h"
#include "vim/lines.h"
#include "vim/normal.h"
#include "vim/objects.h"
#include "vim/operators.h"
#include "vim/pending.h"
#include "vim/put.h"
#include "vim/regions.h"
#include "vim/registers.h"
#include "vim/room.h"
#include "vim/scratch.h"
#include "vim/structs.h"
#include "vim/surround.h"
#include "vim/targets.h"

#include <stdbool.h>
#include <stddef.h>
#include <stdint.h>

/// A place that has only blanks before it, until a line break. `*at` is after the break.
static bool again_is_after_break(bk_vim_text text, uint32_t from, uint32_t *at) {
    uint32_t start = from;
    BK_ASSERT(from <= text.size);
    while (start > 0 && bk_vim_is_blank_at(text, start - 1U)) start -= 1;
    BK_ASSERT(start <= from);
    *at = start;
    return start > 0 && text.bytes[start - 1U] == '\n';
}

static bool again_starts_with_break(bk_vim_text text) {
    BK_ASSERT(text.bytes != NULL || text.size == 0);
    const bool starts = text.size > 0 && text.bytes[0] == '\n';
    BK_ASSERT(!starts || text.size > 0);
    return starts;
}

static bk_vim_text again_join(
    bk_vim_window *window, bk_vim_text first, bk_vim_text second, bk_vim_text third) {
    bk_vim_build build = bk_vim_build_open(&window->vim->scratch);
    BK_ASSERT(first.bytes != NULL || first.size == 0);
    BK_ASSERT(third.bytes != NULL || third.size == 0);
    bk_vim_build_add(&build, first);
    bk_vim_build_add(&build, second);
    bk_vim_build_add(&build, third);
    return bk_vim_build_text(&build);
}

/// `s:fixindent`: each tab is `'shiftwidth'` spaces, each line that is not empty has the
/// indentation before, and then without `'expandtab'` each `'tabstop'` spaces are a tab.
static bk_vim_text again_indent(bk_vim_window *window, bk_vim_text text, bk_vim_text indent) {
    const bk_vim_buffer_options *options = &window->buffer->options;
    const uint32_t width = bk_vim_shift_width(window);
    bk_vim_build build = bk_vim_build_open(&window->vim->scratch);
    bool is_start = true;
    BK_ASSERT(options->tab_size > 0);
    BK_ASSERT(width > 0);
    for (uint32_t at = 0; at < text.size; at += 1) {
        const uint8_t byte = text.bytes[at];
        for (uint32_t blank = 0; is_start && byte != '\n' && blank < indent.size; blank += 1) {
            const bool is_tab = indent.bytes[blank] == '\t';
            bk_vim_build_fill(&build, ' ', is_tab ? width : 1U);
        }
        is_start = byte == '\n';
        if (byte == '\t') {
            bk_vim_build_fill(&build, ' ', width);
        } else {
            bk_vim_build_fill(&build, byte, 1);
        }
    }
    if (options->expands_tab) return bk_vim_build_text(&build);
    const bk_vim_text spaces = bk_vim_build_text(&build);
    bk_vim_build tabs = bk_vim_build_open(&window->vim->scratch);
    uint32_t count = 0;
    for (uint32_t at = 0; at <= spaces.size; at += 1) {
        if (at < spaces.size && spaces.bytes[at] == ' ') {
            count += 1;
            continue;
        }
        bk_vim_build_fill(&tabs, '\t', count / options->tab_size);
        bk_vim_build_fill(&tabs, ' ', count % options->tab_size);
        count = 0;
        if (at < spaces.size) bk_vim_build_fill(&tabs, spaces.bytes[at], 1);
    }
    BK_ASSERT(count == 0);
    return bk_vim_build_text(&tabs);
}

/// What goes before a text and after it, while it is built.
typedef struct again_wrap {
    bk_vim_text before;
    bk_vim_text text;
    bk_vim_text after;
} again_wrap;

/// The pair of some lines has lines of its own.
static void again_wrap_lines(
    bk_vim_window *window, again_wrap *wrap, bk_vim_text indent, bool is_special) {
    const bk_vim_text none = {0};
    const bk_vim_text line_break = BK_VIM_TEXT("\n");
    wrap->after = again_join(window, indent, wrap->after, none);
    const uint32_t size = wrap->text.size;
    BK_ASSERT(wrap->before.size > 0);
    if (size == 0 || wrap->text.bytes[size - 1U] != '\n') {
        wrap->text = again_join(window, wrap->text, line_break, none);
    }
    if (again_starts_with_break(wrap->text)) {
        return; // The text brings its own break.
    }
    wrap->before = again_join(
        window, wrap->before, line_break, is_special ? BK_VIM_TEXT("\t") : none);
}

bk_vim_text bk_vim_surround_wrap(bk_vim_window *window, bk_vim_text text, const bk_vim_pair *pair,
    bool is_lines, bool is_special) {
    const bk_vim_text none = {0};
    const uint8_t opens[] = {pair->opens, ' '};
    const uint8_t closes[] = {' ', pair->closes};
    BK_ASSERT(pair->opens != 0);
    // The lines go without the spaces inside of the pair.
    const bool has_spaces = pair->has_spaces && !is_lines && !is_special;
    again_wrap wrap = {.before = {.bytes = opens, .size = has_spaces ? 2 : 1},
        .text = text,
        .after = {.bytes = has_spaces ? closes : closes + 1, .size = has_spaces ? 2 : 1}};
    const uint32_t row = bk_vim_place_of(window, window->cursor).row;
    const uint32_t start = bk_vim_line_start(window, row);
    const bk_vim_text indent = is_lines ? bk_vim_text_keep(&window->vim->scratch,
                                              bk_vim_text_part(text, 0, bk_vim_blanks(text)))
                                        : bk_vim_copy(window, start,
                                              start + bk_vim_first_letter(window, row));
    if (is_lines || is_special) again_wrap_lines(window, &wrap, indent, is_special);
    uint32_t after_break = 0;
    if (is_lines) {
        // A last line of only blanks loses its break.
        const uint32_t size = wrap.text.size;
        if (size >= 2 && again_is_after_break(wrap.text, size - 1U, &after_break)) {
            wrap.text.size = size - 1U;
        }
        wrap.before = again_join(window, indent, wrap.before, none);
    }
    if (again_is_after_break(wrap.before, wrap.before.size, &after_break)) {
        const bk_vim_text padding = bk_vim_text_part(wrap.before, after_break, wrap.before.size);
        if (!is_lines) wrap.text = again_join(window, indent, wrap.text, none);
        wrap.before.size = after_break;
        wrap.text = again_indent(window, wrap.text, padding);
    }
    BK_ASSERT(wrap.after.size > 0);
    return again_join(window, wrap.before, wrap.text, wrap.after);
}

/// `""` as `setreg` leaves it: it is the register `"0`.
static bool again_register_set(bk_vim_window *window, bk_vim_text text, bk_vim_kind kind) {
    bk_vim_registers *registers = &window->vim->registers;
    const bk_vim_register_text own = {.text = text, .kind = kind};
    BK_ASSERT(kind != BK_VIM_BLOCK || text.size > 0);
    if (!bk_vim_register_write(registers, '"', &own)) return false;
    BK_ASSERT(registers->unnamed == '0');
    return true;
}

/// A copy of `""`.
static bk_vim_register_text again_register(bk_vim_window *window) {
    bk_vim_register_text read = {0};
    BK_ASSERT(window->vim != NULL);
    (void)bk_vim_register_read(&window->vim->registers, '"', &read);
    if (read.text.size > 0) read.text = bk_vim_text_keep(&window->vim->scratch, read.text);
    BK_ASSERT(read.kind <= BK_VIM_BLOCK);
    return read;
}

static bool again_go(bk_vim_window *window, const bk_vim_move *move) {
    bk_vim_target target = {0};
    BK_ASSERT(move->op == BK_VIM_OP_NONE);
    if (!bk_vim_motion_find(window, move, &target)) return false;
    window->cursor = bk_vim_byte_on_letter(window, target.place);
    BK_ASSERT(window->cursor <= bk_vim_size(window));
    return true;
}

static bool again_delete_to(bk_vim_window *window, const bk_vim_move *move, uint32_t reg) {
    bk_vim_target target = {0};
    const bk_vim_place from = bk_vim_place_of(window, window->cursor);
    BK_ASSERT(move->op == BK_VIM_OP_DELETE);
    if (!bk_vim_motion_find(window, move, &target)) return false;
    const bk_vim_region region = bk_vim_region_to(window, BK_VIM_OP_DELETE, from, &target);
    BK_ASSERT(region.start.row <= region.end.row);
    return bk_vim_operate(window, BK_VIM_OP_DELETE, &region, reg, 1);
}

/// `di(`, `d2i"`, `daw`.
static bool again_delete_object(
    bk_vim_window *window, uint32_t letter, bool is_around, uint32_t count) {
    bk_vim_region found = {0};
    BK_ASSERT(count > 0);
    if (!bk_vim_object_find(window, letter, is_around, count, &found)) return false;
    const bk_vim_target target = {.place = found.end,
        .reach = found.kind == BK_VIM_LINES ? BK_VIM_BY_LINES
                 : found.is_inclusive       ? BK_VIM_INCLUSIVE
                                            : BK_VIM_EXCLUSIVE,
        .is_exact = letter == 't'};
    const bk_vim_region region = bk_vim_region_to(window, BK_VIM_OP_DELETE, found.start, &target);
    BK_ASSERT(region.start.row <= region.end.row);
    return bk_vim_operate(window, BK_VIM_OP_DELETE, &region, 0, 1);
}

static bool again_is_sign(uint32_t letter) {
    static const uint8_t others[] = "[](){}<>\"'`";
    BK_ASSERT(letter < 0x80U);
    if (letter <= ' ' || letter == 0x7FU) return false;
    if (bk_vim_is_alpha(letter) || bk_vim_is_digit(letter)) return false;
    const bk_vim_text brackets = {.bytes = others, .size = sizeof(others) - 1U};
    BK_ASSERT(brackets.size == 11);
    return bk_vim_text_find(brackets, 0, (uint8_t)letter) == brackets.size;
}

/// What is inside goes to `""`. If it could not be, the register stays empty.
static void again_take_inside(bk_vim_window *window, uint32_t letter, uint32_t count) {
    BK_ASSERT(letter < 0x80U);
    BK_ASSERT(count > 0);
    if (letter == '/') {
        bk_vim_move move = {.motion = BK_VIM_MOTION_BRACKET, .letter = '/', .count = count};
        if (!again_go(window, &move)) return;
        move.is_forward = true;
        move.op = BK_VIM_OP_DELETE;
        (void)again_delete_to(window, &move, 0);
        return;
    }
    if (!again_is_sign(letter)) {
        (void)again_delete_object(window, letter, false, count);
        return;
    }
    bk_vim_move move = {.motion = BK_VIM_MOTION_FIND, .command = 'T', .letter = letter};
    (void)again_go(window, &move);
    if (bk_vim_letter_at(window, bk_vim_place_of(window, window->cursor)) == letter) {
        const bk_vim_move right = {.motion = BK_VIM_MOTION_RIGHT};
        (void)again_go(window, &right);
    }
    move.command = 't';
    move.op = BK_VIM_OP_DELETE;
    (void)again_delete_to(window, &move, 0);
}

/// One letter back, also to the line before.
static void again_step_back(bk_vim_window *window) {
    const bk_vim_place at = bk_vim_place_of(window, window->cursor);
    BK_ASSERT(window->cursor <= bk_vim_size(window));
    if (at.column > 0) {
        window->cursor -= at.column - bk_vim_letter_before(window, at);
        return;
    }
    for (uint32_t row = at.row; row > 0; row -= 1) {
        if (bk_vim_line_size(window, row - 1U) == 0) continue;
        window->cursor = bk_vim_line_start(window, row - 1U) + bk_vim_last_column(window, row - 1U);
        break;
    }
    BK_ASSERT(window->cursor <= bk_vim_size(window));
}

/// The quotes with a space between them, so that the object finds them empty.
static bool again_take_quotes(bk_vim_window *window, uint32_t letter) {
    const uint32_t cursor = window->cursor;
    BK_ASSERT(letter < 0x80U);
    if (!bk_vim_change(window, cursor, cursor, BK_VIM_TEXT(" "))) return false;
    window->cursor = cursor;
    (void)again_delete_object(window, letter, false, 2);
    const bk_vim_register_text taken = again_register(window);
    const uint32_t space = bk_vim_text_find(taken.text, 0, ' ');
    BK_ASSERT(space <= taken.text.size);
    const bk_vim_text rest = bk_vim_text_part(taken.text, space + 1U, taken.text.size);
    return again_register_set(window,
        again_join(window, bk_vim_text_part(taken.text, 0, space), rest, (bk_vim_text){0}),
        taken.kind);
}

/// `/* */` with what is left of it in the text.
static bool again_take_comment(bk_vim_window *window, bk_vim_text *text) {
    const bk_vim_move right = {.motion = BK_VIM_MOTION_RIGHT, .op = BK_VIM_OP_DELETE};
    BK_ASSERT(text->size > 0);
    (void)again_delete_to(window, &right, '_');
    if (bk_vim_text_starts(*text, BK_VIM_TEXT("/*"))) {
        const bool has_space = text->size > 2 && text->bytes[2] == ' ';
        *text = bk_vim_text_part(*text, has_space ? 3 : 2, text->size);
    }
    if (text->size > 0 && text->bytes[text->size - 1U] == '*') {
        const bool has_space = text->size > 1 && text->bytes[text->size - 2U] == ' ';
        text->size -= has_space ? 2 : 1;
    }
    return again_register_set(window, BK_VIM_TEXT("/**/"), BK_VIM_CHARS);
}

/// What surrounds it goes to `""`, once its inside is empty.
static bool again_take_around(bk_vim_window *window, uint32_t letter, bk_vim_text *text) {
    const bk_vim_text none = {0};
    BK_ASSERT(letter < 0x80U);
    BK_ASSERT(text->size > 0);
    if (letter == 'p') return again_register_set(window, none, BK_VIM_LINES);
    if (letter == 's' || letter == 'w' || letter == 'W') {
        return again_register_set(window, none, BK_VIM_CHARS);
    }
    if (letter == '"' || letter == '\'' || letter == '`') return again_take_quotes(window, letter);
    if (letter == '/') return again_take_comment(window, text);
    if (again_is_sign(letter)) {
        bk_vim_move move = {.motion = BK_VIM_MOTION_FIND, .command = 'F', .letter = letter};
        (void)again_go(window, &move);
        move.command = 'f';
        move.op = BK_VIM_OP_DELETE;
        (void)again_delete_to(window, &move, 0);
        return true;
    }
    again_step_back(window);
    (void)again_delete_object(window, letter, true, 1);
    return true;
}

/// One line between two breaks, after the indentation of the old one, goes alone.
static bk_vim_text again_lone_line(bk_vim_text text, bk_vim_text old) {
    BK_ASSERT(text.bytes != NULL || text.size == 0);
    if (!again_starts_with_break(text)) return text;
    const bk_vim_text rest = bk_vim_text_part(text, 1, text.size);
    if (!bk_vim_text_starts(rest, old)) return text;
    const bk_vim_text body = bk_vim_text_part(rest, old.size, rest.size);
    const uint32_t end = bk_vim_text_find(body, 0, '\n');
    if (end == body.size) return text;
    const bk_vim_text after = bk_vim_text_part(body, end + 1U, body.size);
    BK_ASSERT(end < body.size);
    return bk_vim_blanks(after) == after.size ? bk_vim_text_part(body, 0, end) : text;
}

/// Whether the cursor and what was deleted are at the end of the line, so that the text goes after.
static bool again_is_at_end(const bk_vim_window *window) {
    const bk_vim_place at = bk_vim_place_of(window, window->cursor);
    const uint32_t line_size = bk_vim_line_size(window, at.row);
    const uint32_t mark = bk_vim_mark_place(window, &window->buffer->specials[BK_VIM_MARK_END]);
    const uint32_t size = bk_vim_size(window);
    const uint32_t deleted = mark == BK_VIM_NOWHERE ? window->cursor : mark;
    const bk_vim_place end = bk_vim_place_of(window, deleted < size ? deleted : size);
    BK_ASSERT(at.column <= line_size);
    BK_ASSERT(deleted <= size);
    if (end.column != line_size) return false;
    return line_size == 0 ||
           (at.column < line_size && bk_vim_letter_after(window, at) == line_size);
}

/// `.` does the last command of the plugin again, which is not the whole of it.
static void again_repeats(bk_vim_window *window, uint32_t key, uint32_t key_after, uint32_t reg) {
    bk_vim_pending_clear(window);
    BK_ASSERT(window->pending.keys_count == 0);
    window->pending.reg = reg;
    (void)bk_vim_pending_add(window, key, true);
    if (key_after != 0) (void)bk_vim_pending_add(window, key_after, true);
    bk_vim_command_changed(window, NULL);
    BK_ASSERT(window->pending.keys_count == 0);
}

/// Puts the text back, and takes the blanks away if it left a line with only them.
static bool again_put(bk_vim_window *window, bk_vim_text text, bool is_before) {
    const bk_vim_put_how how = {.reg = '"', .count = 1, .is_before = is_before};
    if (!bk_vim_put(window, &how)) return false;
    again_repeats(window, is_before ? 'P' : 'p', 0, '"');
    const uint32_t start = bk_vim_mark_place(window, &window->buffer->specials[BK_VIM_MARK_START]);
    if (start != BK_VIM_NOWHERE) window->cursor = start;
    BK_ASSERT(window->cursor <= bk_vim_size(window));
    const uint32_t row = bk_vim_place_of(window, window->cursor).row;
    const uint32_t size = bk_vim_line_size(window, row);
    const bool is_blank = size > 0 && bk_vim_first_letter(window, row) == size;
    const uint32_t blanks = bk_vim_blanks(text);
    if (!is_blank || blanks == text.size || text.bytes[blanks] != '\n') return true;
    if (!bk_vim_operate_lines(window, BK_VIM_OP_CHANGE, 1)) return false;
    again_repeats(window, 'c', 'c', 0);
    BK_ASSERT(window->mode == BK_VIM_INSERT);
    return bk_vim_insert_close(window);
}

/// Everything but the register that it leaves as it was.
static bool again_do(
    bk_vim_window *window, uint32_t letter, const bk_vim_pair *pair, uint32_t count) {
    const bk_vim_text none = {0};
    if (!again_register_set(window, none, BK_VIM_CHARS)) return false;
    again_take_inside(window, letter, count);
    bk_vim_text text = again_register(window).text;
    if (text.size == 0) return true;
    const uint32_t row = bk_vim_place_of(window, window->cursor).row;
    const bk_vim_text old = bk_vim_text_keep(&window->vim->scratch, bk_vim_line(window, row));
    if (window->vim->scratch.is_full) return false;
    if (!again_take_around(window, letter, &text)) return false;
    const bk_vim_register_text removed = again_register(window);
    const uint32_t removed_size = bk_vim_text_find(removed.text, 0, '\n');
    const uint32_t head = removed_size < old.size ? old.size - removed_size : 0;
    const bk_vim_text old_head = bk_vim_text_part(old, 0, head);
    if (letter == '[' || letter == '(' || letter == '{' || letter == '<' || letter == 'T') {
        text = bk_vim_text_trim(text);
    }
    const uint32_t row_now = bk_vim_place_of(window, window->cursor).row;
    bool is_before = !(row_now + 1U < row && removed.kind == BK_VIM_LINES);
    if (again_is_at_end(window)) {
        const bool is_blank = bk_vim_blanks(old_head) == old_head.size;
        if (is_blank && pair == NULL) text = again_lone_line(text, old_head);
        is_before = false;
    }
    bk_vim_text wrapped = text;
    const bool is_lines = removed.kind == BK_VIM_LINES;
    if (pair != NULL) wrapped = bk_vim_surround_wrap(window, text, pair, is_lines, false);
    BK_ASSERT(removed.kind != BK_VIM_BLOCK);
    if (!again_register_set(window, wrapped, removed.kind)) return false;
    BK_ASSERT(window->cursor <= bk_vim_size(window));
    return again_put(window, text, is_before);
}

bool bk_vim_surround_again(
    bk_vim_window *window, uint32_t letter, const bk_vim_pair *pair, uint32_t count) {
    BK_ASSERT(window->pending.keys_count == 0);
    BK_ASSERT(count > 0);
    if (letter >= 0x80U) return true;
    const uint32_t own = letter == 'a' ? (uint32_t)'>' : letter == 'r' ? (uint32_t)']' : letter;
    const bk_vim_register_text before = again_register(window);
    bk_vim_region area = {0};
    uint64_t bytes = 0;
    const uint32_t cursor = window->cursor;
    if (bk_vim_object_find(window, own, true, count, &area)) {
        bytes = bk_vim_line_end(window, area.end.row) - bk_vim_line_start(window, area.start.row);
    }
    window->cursor = cursor;
    // It is several commands, and writes the registers before the first one.
    if (!bk_vim_room_ask(window, 16, 4U * (bytes + 256U))) return false;
    bk_vim_change_begin(window);
    const bool is_done = again_do(window, own, pair, count);
    bk_vim_change_end(window);
    const bool is_back = again_register_set(window, before.text, before.kind);
    window->cursor = bk_vim_byte_on_letter(window, bk_vim_place_of(window, window->cursor));
    window->wants_again = true;
    return is_done && is_back;
}

// The motions between things that open and close: brackets, comments and the conditions of C.
#define BLK_UNSTABLE
#include "vim/motions.h"

#include "base/assert.h"

#include "vim/lines.h"
#include "vim/scratch.h"
#include "vim/structs.h"
#include "vim/walk.h"

#include <stdbool.h>
#include <stddef.h>
#include <stdint.h>

bool bk_vim_find_bracket(const bk_vim_window *window, bk_vim_place *place, uint32_t opens,
    uint32_t closes, bool is_forward) {
    BK_ASSERT(opens != closes);
    BK_ASSERT(place->row <= bk_vim_row_last(window));
    bk_vim_walk walk = bk_vim_walk_open(window, *place, false);
    uint32_t depth = 0;
    while ((is_forward ? bk_vim_walk_on(&walk) : bk_vim_walk_back(&walk)) != BK_VIM_STEP_NONE) {
        const uint32_t letter = bk_vim_walk_letter(&walk);
        if (letter == opens) {
            depth += 1;
        } else if (letter == closes) {
            if (depth == 0) {
                *place = walk.at;
                return true;
            }
            depth -= 1;
        }
    }
    return false;
}

typedef struct brackets_pair {
    uint32_t other;
    bool is_forward;
} brackets_pair;

static brackets_pair brackets_other(uint32_t letter) {
    static const char opens[] = "([{";
    static const char closes[] = ")]}";
    for (uint32_t at = 0; at < 3; at += 1) {
        if (letter == (uint32_t)opens[at]) {
            return (brackets_pair){.other = (uint32_t)closes[at], .is_forward = true};
        }
        if (letter == (uint32_t)closes[at]) return (brackets_pair){.other = (uint32_t)opens[at]};
    }
    BK_ASSERT(letter != '(');
    BK_ASSERT(letter != ')');
    return (brackets_pair){0};
}

/// The end of a comment from a place on, at its last letter.
static bool brackets_comment_end(const bk_vim_window *window, bk_vim_place *place) {
    const uint32_t last = bk_vim_row_last(window);
    BK_ASSERT(place->row <= last);
    uint32_t from = place->column;
    for (uint32_t row = place->row; row <= last; row += 1) {
        const bk_vim_text line = bk_vim_line(window, row);
        for (uint32_t at = from; at + 1U < line.size; at += 1) {
            if (line.bytes[at] == '*' && line.bytes[at + 1U] == '/') {
                *place = (bk_vim_place){.row = row, .column = at + 1U};
                BK_ASSERT(place->column < line.size);
                return true;
            }
        }
        from = 0;
    }
    return false;
}

/// The start of a comment that is whole before a place.
static bool brackets_comment_start(const bk_vim_window *window, bk_vim_place *place) {
    BK_ASSERT(place->row <= bk_vim_row_last(window));
    uint32_t end = place->column;
    for (uint32_t left = place->row + 1U; left > 0; left -= 1) {
        const bk_vim_text line = bk_vim_line(window, left - 1U);
        for (uint32_t at = end < line.size ? end : line.size; at >= 2; at -= 1) {
            if (line.bytes[at - 2U] == '/' && line.bytes[at - 1U] == '*') {
                *place = (bk_vim_place){.row = left - 1U, .column = at - 2U};
                BK_ASSERT(place->column < line.size);
                return true;
            }
        }
        end = BK_VIM_COLUMN_MAX;
    }
    return false;
}

typedef enum brackets_condition {
    CONDITION_NONE,
    CONDITION_IF,
    CONDITION_ELSE,
    CONDITION_END,
} brackets_condition;

static brackets_condition brackets_condition_of(const bk_vim_window *window, uint32_t row) {
    bk_vim_text line = bk_vim_text_trim_start(bk_vim_line(window, row));
    BK_ASSERT(line.bytes != NULL || line.size == 0);
    if (line.size == 0 || line.bytes[0] != '#') return CONDITION_NONE;
    line = bk_vim_text_trim_start(bk_vim_text_part(line, 1, line.size));
    BK_ASSERT(!bk_vim_is_blank_at(line, 0));
    if (bk_vim_text_starts(line, BK_VIM_TEXT("if"))) return CONDITION_IF;
    if (bk_vim_text_starts(line, BK_VIM_TEXT("el"))) return CONDITION_ELSE;
    return bk_vim_text_starts(line, BK_VIM_TEXT("endif")) ? CONDITION_END : CONDITION_NONE;
}

/// The next condition of the same level, or the one before. Going back from an `#endif`, `%` does
/// not stop at an `#else`.
static bool brackets_condition_step(
    const bk_vim_window *window, uint32_t *row, bool is_forward, bool stops_at_else) {
    const uint32_t last = bk_vim_row_last(window);
    BK_ASSERT(*row <= last);
    const brackets_condition deeper = is_forward ? CONDITION_IF : CONDITION_END;
    const brackets_condition ends = is_forward ? CONDITION_END : CONDITION_IF;
    uint32_t depth = 0;
    uint32_t at = *row;
    while (at != (is_forward ? last : 0U)) {
        at = is_forward ? at + 1U : at - 1U;
        const brackets_condition found = brackets_condition_of(window, at);
        const bool stops = found == ends || (found == CONDITION_ELSE && stops_at_else);
        if (stops && depth == 0) {
            *row = at;
            return true;
        }
        if (found == deeper) depth += 1;
        if (found == ends) depth -= 1;
    }
    BK_ASSERT(at <= last);
    return false;
}

static bool brackets_match_condition(const bk_vim_window *window, bk_vim_place *place) {
    const brackets_condition here = brackets_condition_of(window, place->row);
    if (here == CONDITION_NONE) return false;
    uint32_t row = place->row;
    if (!brackets_condition_step(window, &row, here != CONDITION_END, here != CONDITION_END)) {
        return false;
    }
    BK_ASSERT(row != place->row);
    const bool is_else = brackets_condition_of(window, row) == CONDITION_ELSE;
    *place = (bk_vim_place){.row = row, .column = is_else ? 0 : bk_vim_first_letter(window, row)};
    BK_ASSERT(place->row <= bk_vim_row_last(window));
    return true;
}

bool bk_vim_find_match(const bk_vim_window *window, bk_vim_place *place) {
    const bk_vim_text line = bk_vim_line(window, place->row);
    const uint32_t at = place->column;
    BK_ASSERT(at <= line.size);
    if (at < line.size) {
        const uint8_t here = line.bytes[at];
        const uint8_t after = at + 1U < line.size ? line.bytes[at + 1U] : 0;
        const uint8_t before = at > 0 ? line.bytes[at - 1U] : 0;
        if (here == '/' && after == '*') {
            place->column += 2U;
            return brackets_comment_end(window, place);
        }
        if (here == '/' && before == '*') place->column -= 1U;
        if ((here == '/' && before == '*') || (here == '*' && after == '/')) {
            return brackets_comment_start(window, place);
        }
    }
    const uint32_t blanks = bk_vim_blanks(line);
    if (blanks < line.size && line.bytes[blanks] == '#' && at <= blanks) {
        return brackets_match_condition(window, place);
    }
    for (uint32_t next = at; next < line.size; next = bk_vim_step_after(line, next)) {
        const uint32_t letter = bk_vim_letter_in(line, next);
        const brackets_pair pair = brackets_other(letter);
        if (pair.other == 0) continue;
        place->column = next;
        return bk_vim_find_bracket(window, place, letter, pair.other, pair.is_forward);
    }
    BK_ASSERT(place->column == at);
    return false;
}

/// The next `{` of a method, or its `}`, inside of what is around the cursor.
static bool brackets_method(
    const bk_vim_window *window, bk_vim_place *place, bool is_forward, bool wants_end) {
    bk_vim_walk walk = bk_vim_walk_open(window, *place, false);
    BK_ASSERT(walk.at.row == place->row);
    // What goes deeper in this direction, and what comes out.
    const uint32_t deeper = is_forward ? '{' : '}';
    const uint32_t out = is_forward ? '}' : '{';
    const bool wants_deeper = is_forward != wants_end;
    uint32_t depth = 0;
    bool is_found = false;
    while (!is_found) {
        const bk_vim_step step = is_forward ? bk_vim_walk_on(&walk) : bk_vim_walk_back(&walk);
        if (step == BK_VIM_STEP_NONE) return false;
        const uint32_t letter = bk_vim_walk_letter(&walk);
        if (letter == deeper) {
            is_found = wants_deeper && depth == 0;
            depth += 1;
        } else if (letter == out) {
            if (depth == 0 && wants_deeper) return false;
            if (depth > 0) depth -= 1;
            is_found = depth == 0 && !wants_deeper;
        }
    }
    *place = walk.at;
    BK_ASSERT(place->row <= bk_vim_row_last(window));
    return true;
}

static bool brackets_jump_once(
    const bk_vim_window *window, bk_vim_place *place, bk_vim_jump jump, bool is_forward) {
    BK_ASSERT(place->row <= bk_vim_row_last(window));
    switch (jump) {
    case BK_VIM_JUMP_ROUND:
        return bk_vim_find_bracket(
            window, place, is_forward ? '(' : ')', is_forward ? ')' : '(', is_forward);
    case BK_VIM_JUMP_CURLY:
        return bk_vim_find_bracket(
            window, place, is_forward ? '{' : '}', is_forward ? '}' : '{', is_forward);
    case BK_VIM_JUMP_METHOD:
        return brackets_method(window, place, is_forward, false);
    case BK_VIM_JUMP_METHOD_END:
        return brackets_method(window, place, is_forward, true);
    case BK_VIM_JUMP_COMMENT:
        if (!is_forward) return brackets_comment_start(window, place);
        place->column += 1U;
        return brackets_comment_end(window, place);
    case BK_VIM_JUMP_CONDITION:
        if (!brackets_condition_step(window, &place->row, is_forward, true)) return false;
        place->column = bk_vim_first_letter(window, place->row);
        return true;
    }
    BK_ASSERT(false);
    return false;
}

bool bk_vim_find_jump(const bk_vim_window *window, bk_vim_place *place, bk_vim_jump jump,
    bool is_forward, uint32_t count) {
    BK_ASSERT(count > 0);
    bk_vim_place at = *place;
    bool has_moved = false;
    for (uint32_t left = count; left > 0; left -= 1) {
        bk_vim_place next = at;
        if (!brackets_jump_once(window, &next, jump, is_forward)) break;
        at = next;
        has_moved = true;
    }
    BK_ASSERT(at.row <= bk_vim_row_last(window));
    *place = at;
    return has_moved;
}

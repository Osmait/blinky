#define BLK_UNSTABLE
#include "vim/targets.h"

#include "base/assert.h"

#include "vim/edits.h"
#include "vim/events.h"
#include "vim/folds.h"
#include "vim/jumps.h"
#include "vim/key.h"
#include "vim/lines.h"
#include "vim/near.h"
#include "vim/operators.h"
#include "vim/screen.h"
#include "vim/search.h"
#include "vim/structs.h"
#include "vim/targets_far.h"
#include "vim/walk.h"

#include <stdbool.h>
#include <stddef.h>
#include <stdint.h>

/// The keys that move, with Shift, Control or both. The others of these are not motions in Vim.
static bk_vim_motion targets_modified(uint32_t key) {
    static const struct {
        uint32_t code;
        bk_vim_motion shift;
        bk_vim_motion control;
        bk_vim_motion both;
    } motions[] = {{BK_VIM_KEY_LEFT, BK_VIM_MOTION_WORD_BEFORE, BK_VIM_MOTION_BIG_WORD_BEFORE,
                       BK_VIM_MOTION_WORD_BEFORE},
        {BK_VIM_KEY_BACKSPACE, BK_VIM_MOTION_WORD_BEFORE, BK_VIM_MOTION_BIG_WORD_BEFORE,
            BK_VIM_MOTION_WORD_BEFORE},
        {BK_VIM_KEY_RIGHT, BK_VIM_MOTION_WORD, BK_VIM_MOTION_BIG_WORD, BK_VIM_MOTION_WORD},
        {BK_VIM_KEY_UP, BK_VIM_MOTION_NONE, BK_VIM_MOTION_UP, BK_VIM_MOTION_NONE},
        {BK_VIM_KEY_DOWN, BK_VIM_MOTION_NONE, BK_VIM_MOTION_DOWN, BK_VIM_MOTION_NONE},
        {BK_VIM_KEY_HOME, BK_VIM_MOTION_LINE_START, BK_VIM_MOTION_TOP, BK_VIM_MOTION_TOP},
        {BK_VIM_KEY_END, BK_VIM_MOTION_LINE_END, BK_VIM_MOTION_TEXT_END, BK_VIM_MOTION_TEXT_END},
        {BK_VIM_KEY_ENTER, BK_VIM_MOTION_NONE, BK_VIM_MOTION_NEXT_LINE, BK_VIM_MOTION_NONE}};
    const uint32_t code = bk_vim_key_code(key);
    const uint32_t modifiers = key & BK_VIM_MODIFIERS;
    BK_ASSERT(modifiers != 0);
    BK_ASSERT(code + modifiers == key);
    for (uint32_t index = 0; index < sizeof(motions) / sizeof(motions[0]); index += 1) {
        if (motions[index].code != code) continue;
        if (modifiers == BK_VIM_SHIFT) return motions[index].shift;
        if (modifiers == BK_VIM_CONTROL) return motions[index].control;
        const bool is_both = modifiers == (BK_VIM_SHIFT | BK_VIM_CONTROL);
        return is_both ? motions[index].both : BK_VIM_MOTION_NONE;
    }
    return BK_VIM_MOTION_NONE;
}

bk_vim_motion bk_vim_motion_of(uint32_t key) {
    static const struct {
        uint32_t key;
        bk_vim_motion motion;
    } motions[] = {{'h', BK_VIM_MOTION_LEFT}, {BK_VIM_KEY_LEFT, BK_VIM_MOTION_ARROW_LEFT},
        {BK_VIM_CTRL('h'), BK_VIM_MOTION_BACKSPACE},
        {BK_VIM_KEY_BACKSPACE, BK_VIM_MOTION_BACKSPACE}, {'l', BK_VIM_MOTION_RIGHT},
        {BK_VIM_KEY_RIGHT, BK_VIM_MOTION_ARROW_RIGHT}, {' ', BK_VIM_MOTION_SPACE},
        {'j', BK_VIM_MOTION_DOWN}, {BK_VIM_KEY_DOWN, BK_VIM_MOTION_DOWN},
        {BK_VIM_CTRL('n'), BK_VIM_MOTION_DOWN}, {BK_VIM_CTRL('j'), BK_VIM_MOTION_DOWN},
        {'k', BK_VIM_MOTION_UP}, {BK_VIM_KEY_UP, BK_VIM_MOTION_UP},
        {BK_VIM_CTRL('p'), BK_VIM_MOTION_UP}, {'w', BK_VIM_MOTION_WORD},
        {'W', BK_VIM_MOTION_BIG_WORD}, {'e', BK_VIM_MOTION_WORD_END},
        {'E', BK_VIM_MOTION_BIG_WORD_END}, {'b', BK_VIM_MOTION_WORD_BEFORE},
        {'B', BK_VIM_MOTION_BIG_WORD_BEFORE}, {'0', BK_VIM_MOTION_LINE_START},
        {BK_VIM_KEY_HOME, BK_VIM_MOTION_LINE_START}, {'^', BK_VIM_MOTION_FIRST_LETTER},
        {'$', BK_VIM_MOTION_LINE_END}, {BK_VIM_KEY_END, BK_VIM_MOTION_LINE_END},
        {'|', BK_VIM_MOTION_COLUMN}, {';', BK_VIM_MOTION_FIND_AGAIN},
        {',', BK_VIM_MOTION_FIND_BACK}, {'G', BK_VIM_MOTION_BOTTOM}, {'+', BK_VIM_MOTION_NEXT_LINE},
        {BK_VIM_KEY_ENTER, BK_VIM_MOTION_NEXT_LINE}, {BK_VIM_CTRL('m'), BK_VIM_MOTION_NEXT_LINE},
        {'-', BK_VIM_MOTION_LINE_BEFORE}, {'_', BK_VIM_MOTION_THIS_LINE},
        {'}', BK_VIM_MOTION_PARAGRAPH}, {'{', BK_VIM_MOTION_PARAGRAPH_BEFORE},
        {')', BK_VIM_MOTION_SENTENCE}, {'(', BK_VIM_MOTION_SENTENCE_BEFORE},
        {'%', BK_VIM_MOTION_MATCH}, {'n', BK_VIM_MOTION_SEARCH}, {'N', BK_VIM_MOTION_SEARCH_BACK},
        {'*', BK_VIM_MOTION_STAR}, {'#', BK_VIM_MOTION_HASH}, {'H', BK_VIM_MOTION_SCREEN_TOP},
        {'M', BK_VIM_MOTION_SCREEN_MIDDLE}, {'L', BK_VIM_MOTION_SCREEN_BOTTOM}};
    BK_ASSERT(key != 0 || BK_VIM_MOTION_NONE == 0);
    for (uint32_t index = 0; index < sizeof(motions) / sizeof(motions[0]); index += 1) {
        if (motions[index].key == key) return motions[index].motion;
    }
    BK_ASSERT(key != 'h');
    return (key & BK_VIM_MODIFIERS) != 0 ? targets_modified(key) : BK_VIM_MOTION_NONE;
}

bk_vim_motion bk_vim_motion_after_g(uint32_t key) {
    BK_ASSERT(key != BK_VIM_NOWHERE);
    BK_ASSERT(BK_VIM_MOTION_NONE == 0);
    switch (key) {
    case 'g':
        return BK_VIM_MOTION_TOP;
    case 'e':
        return BK_VIM_MOTION_END_BEFORE;
    case 'E':
        return BK_VIM_MOTION_BIG_END_BEFORE;
    case '_':
        return BK_VIM_MOTION_LAST_LETTER;
    case 'j':
    case BK_VIM_KEY_DOWN:
        return BK_VIM_MOTION_SCREEN_DOWN;
    case 'k':
    case BK_VIM_KEY_UP:
        return BK_VIM_MOTION_SCREEN_UP;
    case '0':
    case BK_VIM_KEY_HOME:
        return BK_VIM_MOTION_ROW_START;
    case '^':
        return BK_VIM_MOTION_ROW_LETTER;
    case '$':
    case BK_VIM_KEY_END:
        return BK_VIM_MOTION_ROW_END;
    case 'm':
        return BK_VIM_MOTION_ROW_MIDDLE;
    case 'M':
        return BK_VIM_MOTION_LINE_MIDDLE;
    case 'o':
        return BK_VIM_MOTION_BYTE;
    case '*':
        return BK_VIM_MOTION_PART_STAR;
    case '#':
        return BK_VIM_MOTION_PART_HASH;
    default:
        return BK_VIM_MOTION_NONE;
    }
}

uint32_t bk_vim_row_column(const bk_vim_window *window, uint32_t row, uint32_t want) {
    const bool past_end = bk_vim_is_visual(window->mode) || window->mode == BK_VIM_INSERT ||
                          window->mode == BK_VIM_REPLACE;
    BK_ASSERT(row <= bk_vim_row_last(window));
    BK_ASSERT(window->buffer != NULL);
    if (want == BK_VIM_COLUMN_MAX) {
        return past_end ? bk_vim_line_size(window, row) : bk_vim_last_column(window, row);
    }
    return bk_vim_column_byte(window, row, want, past_end);
}

/// Whether the key of a motion goes on in the line beside: each one has its letter in
/// `'whichwrap'`.
static bool targets_wraps(const bk_vim_window *window, bk_vim_motion motion) {
    static const uint32_t bits[] = {[BK_VIM_MOTION_LEFT] = BK_VIM_WRAP_H,
        [BK_VIM_MOTION_ARROW_LEFT] = BK_VIM_WRAP_LEFT,
        [BK_VIM_MOTION_BACKSPACE] = BK_VIM_WRAP_BACKSPACE,
        [BK_VIM_MOTION_RIGHT] = BK_VIM_WRAP_L,
        [BK_VIM_MOTION_ARROW_RIGHT] = BK_VIM_WRAP_RIGHT,
        [BK_VIM_MOTION_SPACE] = BK_VIM_WRAP_SPACE};
    BK_ASSERT(motion >= BK_VIM_MOTION_LEFT);
    BK_ASSERT(motion <= BK_VIM_MOTION_SPACE);
    return (window->vim->options.wraps & bits[motion]) != 0;
}

/// `h`, its arrow and Backspace.
static bool targets_left(bk_vim_window *window, const bk_vim_move *move, bk_vim_target *target) {
    bk_vim_place *place = &target->place;
    const bool wraps = targets_wraps(window, move->motion);
    const bool deletes = move->op == BK_VIM_OP_DELETE || move->op == BK_VIM_OP_CHANGE;
    bool has_moved = false;
    bk_vim_near line = bk_vim_near_open(window, place->row);
    for (uint32_t left = move->count == 0 ? 1U : move->count; left > 0; left -= 1) {
        if (place->column > 0) {
            place->column = bk_vim_near_before(&line, place->column);
        } else if (wraps && place->row > 0) {
            place->row -= 1;
            line = bk_vim_near_open(window, place->row);
            place->column = bk_vim_row_column(window, place->row, BK_VIM_COLUMN_MAX);
            if (deletes && line.size > 0) { // The line break is also deleted.
                place->column = line.size;
                target->is_exact = true;
            }
        } else {
            break;
        }
        has_moved = true;
    }
    BK_ASSERT(place->column <= line.size);
    if (has_moved) return true;
    // An operator does its work anyway, with nothing.
    if (move->op != BK_VIM_OP_NONE) bk_vim_ring(window);
    BK_ASSERT(target->reach == BK_VIM_EXCLUSIVE);
    return move->op != BK_VIM_OP_NONE;
}

/// `l`, its arrow and the space.
static bool targets_right(bk_vim_window *window, const bk_vim_move *move, bk_vim_target *target) {
    bk_vim_place *place = &target->place;
    const bool wraps = targets_wraps(window, move->motion);
    const bool is_visual = bk_vim_is_visual(window->mode);
    const bool has_op = move->op != BK_VIM_OP_NONE;
    const uint32_t count = move->count == 0 ? 1U : move->count;
    uint32_t size = bk_vim_line_size(window, place->row);
    BK_ASSERT(target->reach == BK_VIM_EXCLUSIVE);
    for (uint32_t left = count; left > 0; left -= 1) {
        const uint32_t next = place->column < size ? bk_vim_letter_after(window, *place) : size;
        if (is_visual ? place->column < size : next < size) {
            place->column = next;
            target->reach = BK_VIM_EXCLUSIVE;
            continue;
        }
        if (wraps && place->row < bk_vim_row_last(window)) {
            if (has_op && target->reach != BK_VIM_INCLUSIVE && size > 0) {
                target->reach = BK_VIM_INCLUSIVE;
                continue;
            }
            *place = (bk_vim_place){.row = place->row + 1U};
            size = bk_vim_line_size(window, place->row);
            target->reach = BK_VIM_EXCLUSIVE;
            continue;
        }
        if (!has_op && left == count) return false;
        if (has_op && size > 0) target->reach = BK_VIM_INCLUSIVE;
        break;
    }
    BK_ASSERT(place->column <= size);
    return true;
}

static bool targets_rows(bk_vim_window *window, const bk_vim_move *move, bk_vim_target *target) {
    const uint32_t want = bk_vim_want(window);
    const uint32_t count = move->count == 0 ? 1U : move->count;
    const uint32_t last = bk_vim_row_last(window);
    uint32_t *row = &target->place.row;
    BK_ASSERT(*row <= last);
    const bool is_down = move->motion == BK_VIM_MOTION_DOWN;
    const bool is_done = is_down ? bk_vim_fold_down(window, count, row)
                                 : bk_vim_fold_up(window, count, row);
    if (!is_done) return false;
    target->place.column = bk_vim_row_column(window, *row, want);
    target->reach = BK_VIM_BY_LINES;
    target->wants = BK_VIM_WANTS_OLD;
    BK_ASSERT(*row <= last);
    return true;
}

/// `w` and `e`. `cw` on a word is as `ce`, but stays in a word of one letter.
static bool targets_word(bk_vim_window *window, const bk_vim_move *move, bk_vim_target *target) {
    const bk_vim_place from = target->place;
    const bool is_big = move->motion == BK_VIM_MOTION_BIG_WORD ||
                        move->motion == BK_VIM_MOTION_BIG_WORD_END;
    bool to_end = move->motion == BK_VIM_MOTION_WORD_END ||
                  move->motion == BK_VIM_MOTION_BIG_WORD_END;
    const bool has_op = move->op != BK_VIM_OP_NONE;
    const uint32_t count = move->count == 0 ? 1U : move->count;
    bool stops = false;
    const uint32_t here = bk_vim_letter_at(window, from);
    if (!to_end && move->op == BK_VIM_OP_CHANGE && here != BK_VIM_NOWHERE && here != ' ' &&
        here != '\t') {
        to_end = true;
        stops = true;
    }
    target->reach = to_end ? BK_VIM_INCLUSIVE : BK_VIM_EXCLUSIVE;
    bk_vim_walk walk = bk_vim_walk_open(window, from, is_big);
    const bool is_done = to_end ? bk_vim_word_end(&walk, count, stops, false)
                                : bk_vim_word_next(&walk, count, has_op);
    target->place = walk.at;
    if (!is_done && !has_op) {
        if (bk_vim_place_is(walk.at, from)) return false;
        target->is_short = true;
    }
    if (!bk_vim_place_is_before(from, walk.at)) return true;
    // After going forward, never on the end of a line.
    const uint32_t size = bk_vim_line_size(window, walk.at.row);
    if (walk.at.column > 0 && walk.at.column >= size && !bk_vim_is_visual(window->mode)) {
        target->place.column = bk_vim_last_column(window, walk.at.row);
        if (has_op) target->reach = BK_VIM_INCLUSIVE;
    }
    BK_ASSERT(target->place.column <= size);
    BK_ASSERT(count > 0);
    return true;
}

/// There were not so many words. The cursor stays where it got, also when an operator waited and
/// does nothing. False if the motion is none.
static bool targets_word_falls_short(
    bk_vim_window *window, const bk_vim_move *move, bk_vim_place from, bk_vim_target *target) {
    const bk_vim_place at = target->place;
    BK_ASSERT(!bk_vim_place_is_before(from, at));
    if (bk_vim_place_is(at, from)) return false;
    if (move->op != BK_VIM_OP_NONE) {
        window->cursor = bk_vim_byte_on_letter(window, at);
        return false;
    }
    target->is_short = true;
    return true;
}

/// `b` and `ge`.
static bool targets_word_back(
    bk_vim_window *window, const bk_vim_move *move, bk_vim_target *target) {
    const bk_vim_place from = target->place;
    const bool is_big = move->motion == BK_VIM_MOTION_BIG_WORD_BEFORE ||
                        move->motion == BK_VIM_MOTION_BIG_END_BEFORE;
    const uint32_t count = move->count == 0 ? 1U : move->count;
    bk_vim_walk walk = bk_vim_walk_open(window, from, is_big);
    BK_ASSERT(count > 0);
    if (move->motion == BK_VIM_MOTION_WORD_BEFORE ||
        move->motion == BK_VIM_MOTION_BIG_WORD_BEFORE) {
        const bool is_done = bk_vim_word_before(&walk, count, false);
        target->place = walk.at;
        return is_done || targets_word_falls_short(window, move, from, target);
    }
    const bool is_done = bk_vim_word_end_before(&walk, count, false);
    target->place = walk.at;
    if (!is_done && !targets_word_falls_short(window, move, from, target)) return false;
    target->reach = BK_VIM_INCLUSIVE;
    const uint32_t size = bk_vim_line_size(window, walk.at.row);
    if (walk.at.column >= size && size > 0 && !bk_vim_is_visual(window->mode)) {
        target->place.column = bk_vim_last_column(window, walk.at.row);
    }
    BK_ASSERT(target->place.column <= size);
    return true;
}

/// The motions inside of a line, and `$`, which may go down.
static bool targets_line(bk_vim_window *window, const bk_vim_move *move, bk_vim_target *target) {
    bk_vim_place *place = &target->place;
    const uint32_t count = move->count == 0 ? 1U : move->count;
    const uint32_t last = bk_vim_row_last(window);
    BK_ASSERT(place->row <= last);
    const uint32_t down = count - 1U < last - place->row ? place->row + count - 1U : last;
    BK_ASSERT(down >= place->row);
    const bool is_last = count > 1 && place->row == last;
    if (move->motion == BK_VIM_MOTION_LINE_START) {
        place->column = 0;
    } else if (move->motion == BK_VIM_MOTION_FIRST_LETTER) {
        place->column = bk_vim_first_column(window, place->row);
    } else if (move->motion == BK_VIM_MOTION_LINE_END) {
        window->want = BK_VIM_COLUMN_MAX; // Also if it fails.
        window->wants_again = false;
        if (is_last) return false;
        place->row = down;
        place->column = bk_vim_row_column(window, down, BK_VIM_COLUMN_MAX);
        target->reach = BK_VIM_INCLUSIVE;
        target->wants = BK_VIM_WANTS_END;
    } else if (move->motion == BK_VIM_MOTION_LAST_LETTER) {
        window->want = BK_VIM_COLUMN_MAX; // Also if it fails.
        window->wants_again = false;
        if (is_last) return false;
        bk_vim_near line = bk_vim_near_open(window, down);
        uint32_t end = line.size;
        while (end > 0 && bk_vim_near_is_blank(&line, end - 1U)) end -= 1;
        *place = (bk_vim_place){.row = down, .column = bk_vim_near_before(&line, end)};
        target->reach = BK_VIM_INCLUSIVE;
        target->wants = BK_VIM_WANTS_END_ONCE;
    } else {
        window->want = count - 1U;
        window->wants_again = false;
        place->column = bk_vim_row_column(window, place->row, count - 1U);
        target->wants = BK_VIM_WANTS_OLD;
    }
    return true;
}

/// `gM`: the middle of a line, or as many columns of each hundred as the count says.
static bool targets_middle(
    const bk_vim_window *window, const bk_vim_move *move, bk_vim_target *target) {
    const uint32_t row = target->place.row;
    const uint64_t columns = bk_vim_columns_in(window, row);
    BK_ASSERT(move->motion == BK_VIM_MOTION_LINE_MIDDLE);
    BK_ASSERT(target->reach == BK_VIM_EXCLUSIVE);
    const uint32_t part = move->count > 0 && move->count <= 100U ? move->count : 50U;
    target->place.column = bk_vim_row_column(window, row, (uint32_t)(columns * part / 100U));
    return true;
}

/// The column of `G` and the others, with the one that was wanted as it is.
static uint32_t targets_line_column(const bk_vim_window *window, uint32_t row) {
    BK_ASSERT(row <= bk_vim_row_last(window));
    BK_ASSERT(window->vim != NULL);
    if (window->vim->options.starts_line) return bk_vim_first_column(window, row);
    return bk_vim_row_column(window, row, window->want);
}

/// `gg`, `G`, `50%`, `go` and CTRL-End.
static bool targets_whole(bk_vim_window *window, const bk_vim_move *move, bk_vim_target *target) {
    const uint32_t last = bk_vim_row_last(window);
    target->is_jump = true;
    BK_ASSERT(move->motion != BK_VIM_MOTION_MATCH || move->count > 0);
    if (move->motion == BK_VIM_MOTION_BYTE) {
        const uint32_t size = bk_vim_size(window);
        const uint32_t byte = move->count == 0 ? 0U : move->count - 1U;
        const bk_vim_place place = bk_vim_place_of(window, byte < size ? byte : size);
        // An area may end in the line break.
        target->place = bk_vim_is_visual(window->mode) ? place : bk_vim_on_letter(window, place);
        return true;
    }
    uint32_t row = move->motion == BK_VIM_MOTION_TOP ? 0U : last;
    if (move->motion == BK_VIM_MOTION_MATCH) {
        if (move->count > 100U) return false;
        row = (uint32_t)((((uint64_t)move->count * (last + 1U)) + 99U) / 100U) - 1U;
    } else if (move->count > 0) {
        row = move->count - 1U < last ? move->count - 1U : last;
    }
    BK_ASSERT(row <= last);
    if (move->motion == BK_VIM_MOTION_TEXT_END) {
        window->want = BK_VIM_COLUMN_MAX;
        window->wants_again = false;
        const uint32_t column = bk_vim_row_column(window, row, BK_VIM_COLUMN_MAX);
        target->place = (bk_vim_place){.row = row, .column = column};
        target->reach = BK_VIM_INCLUSIVE;
        target->wants = BK_VIM_WANTS_END;
        return true;
    }
    target->place = (bk_vim_place){.row = row, .column = targets_line_column(window, row)};
    target->reach = BK_VIM_BY_LINES;
    target->wants = BK_VIM_WANTS_OLD;
    return true;
}

/// `+`, `-` and `_`.
static bool targets_near_line(
    bk_vim_window *window, const bk_vim_move *move, bk_vim_target *target) {
    const uint32_t last = bk_vim_row_last(window);
    uint32_t row = target->place.row;
    BK_ASSERT(row <= last);
    uint32_t count = move->count == 0 ? 1U : move->count;
    target->reach = BK_VIM_BY_LINES;
    if (move->motion == BK_VIM_MOTION_LINE_BEFORE) {
        if (!bk_vim_fold_up(window, count, &row)) return false;
        target->place = (bk_vim_place){.row = row, .column = bk_vim_first_column(window, row)};
        return true;
    }
    if (move->motion == BK_VIM_MOTION_THIS_LINE) count -= 1;
    if (count > 0 && !bk_vim_fold_down(window, count, &row)) return false;
    uint32_t column = bk_vim_first_column(window, row);
    if (move->motion == BK_VIM_MOTION_THIS_LINE) {
        const uint32_t force = window->pending.force;
        const bool is_chars = force != 0 && force != 'V';
        const bool deletes = move->op == BK_VIM_OP_DELETE && !is_chars;
        if (deletes || move->op == BK_VIM_OP_LEFT || move->op == BK_VIM_OP_RIGHT) {
            column = targets_line_column(window, row);
        } else if (move->op == BK_VIM_OP_YANK) {
            column = bk_vim_row_column(window, row, bk_vim_want(window));
        }
    }
    BK_ASSERT(row <= last);
    target->place = (bk_vim_place){.row = row, .column = column};
    return true;
}

/// Whether `j` measures its column again also when the motion did not find where to go.
static bool targets_measures(bk_vim_motion motion) {
    BK_ASSERT(motion != BK_VIM_MOTION_NONE);
    BK_ASSERT(motion <= BK_VIM_MOTION_SCREEN_BOTTOM);
    const bool is_word = motion >= BK_VIM_MOTION_WORD && motion <= BK_VIM_MOTION_BIG_END_BEFORE;
    const bool is_mark = motion == BK_VIM_MOTION_MARK || motion == BK_VIM_MOTION_MARK_LINE;
    const bool is_part = motion == BK_VIM_MOTION_PARAGRAPH ||
                         motion == BK_VIM_MOTION_PARAGRAPH_BEFORE ||
                         motion == BK_VIM_MOTION_SENTENCE ||
                         motion == BK_VIM_MOTION_SENTENCE_BEFORE || motion == BK_VIM_MOTION_SECTION;
    return is_word || is_mark || is_part || motion == BK_VIM_MOTION_SEARCH ||
           motion == BK_VIM_MOTION_SEARCH_BACK;
}

static bool targets_find(bk_vim_window *window, const bk_vim_move *move, bk_vim_target *target) {
    BK_ASSERT(move->motion != BK_VIM_MOTION_NONE);
    BK_ASSERT(window->cursor <= bk_vim_size(window));
    *target = (bk_vim_target){.place = bk_vim_place_of(window, window->cursor)};
    const bk_vim_motion motion = move->motion; // Each `if` takes the ones up to its last.
    if (motion <= BK_VIM_MOTION_BACKSPACE) return targets_left(window, move, target);
    if (motion <= BK_VIM_MOTION_SPACE) return targets_right(window, move, target);
    if (motion <= BK_VIM_MOTION_DOWN) return targets_rows(window, move, target);
    if (motion <= BK_VIM_MOTION_BIG_WORD_END) return targets_word(window, move, target);
    if (motion <= BK_VIM_MOTION_BIG_END_BEFORE) return targets_word_back(window, move, target);
    if (motion <= BK_VIM_MOTION_COLUMN) return targets_line(window, move, target);
    if (motion == BK_VIM_MOTION_LINE_MIDDLE) return targets_middle(window, move, target);
    if (motion <= BK_VIM_MOTION_FIND_BACK) return bk_vim_target_letter(window, move, target);
    if (motion <= BK_VIM_MOTION_BYTE) return targets_whole(window, move, target);
    if (motion <= BK_VIM_MOTION_THIS_LINE) return targets_near_line(window, move, target);
    if (motion == BK_VIM_MOTION_MATCH && move->count > 0) {
        return targets_whole(window, move, target);
    }
    if (motion <= BK_VIM_MOTION_SECTION) return bk_vim_target_text(window, move, target);
    if (motion <= BK_VIM_MOTION_MARK_LINE) return bk_vim_target_mark(window, move, target);
    if (motion <= BK_VIM_MOTION_PART_HASH) return bk_vim_search_find(window, move, target);
    if (motion <= BK_VIM_MOTION_SCREEN_UP && !bk_vim_screen_is_known(window)) {
        bk_vim_move by_lines = *move;
        const bool is_down = motion == BK_VIM_MOTION_SCREEN_DOWN;
        by_lines.motion = is_down ? BK_VIM_MOTION_DOWN : BK_VIM_MOTION_UP;
        return targets_rows(window, &by_lines, target);
    }
    return bk_vim_screen_find(window, move, target);
}

bool bk_vim_motion_find(bk_vim_window *window, const bk_vim_move *move, bk_vim_target *target) {
    BK_ASSERT(window->buffer != NULL);
    BK_ASSERT(move->motion != BK_VIM_MOTION_NONE);
    const bool is_found = targets_find(window, move, target);
    if (!is_found && targets_measures(move->motion)) window->wants_again = true;
    return is_found;
}

void bk_vim_motion_go(bk_vim_window *window, const bk_vim_target *target) {
    BK_ASSERT(target->place.row <= bk_vim_row_last(window));
    const uint32_t before = window->cursor;
    const uint32_t mark = bk_vim_mark_place(window, &window->jump_mark);
    if (target->is_jump) bk_vim_jump_add(window, before);
    const bk_vim_place place = bk_vim_is_visual(window->mode)
                                   ? bk_vim_in_line(window, target->place)
                                   : bk_vim_on_letter(window, target->place);
    window->cursor = bk_vim_byte_of(window, place);
    if (target->is_jump) bk_vim_jump_check(window, before, mark);
    bk_vim_motion_want(window, target);
    BK_ASSERT(window->cursor <= bk_vim_size(window));
}

void bk_vim_motion_want(bk_vim_window *window, const bk_vim_target *target) {
    BK_ASSERT(target->wants <= BK_VIM_WANTS_END_ONCE);
    BK_ASSERT(window->buffer != NULL);
    if (target->wants == BK_VIM_WANTS_OLD) return;
    const bool to_end = target->wants == BK_VIM_WANTS_END || target->wants == BK_VIM_WANTS_END_ONCE;
    if (to_end) window->want = BK_VIM_COLUMN_MAX;
    window->wants_again = target->wants != BK_VIM_WANTS_END;
    window->area_is_new = false;
}

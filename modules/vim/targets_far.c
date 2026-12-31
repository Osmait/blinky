#define BLK_UNSTABLE
#include "vim/targets_far.h"
#include "vim/insert.h"

#include "base/assert.h"

#include "blinky_vim.h"
#include "vim/edits.h"
#include "vim/events.h"
#include "vim/find_lines.h"
#include "vim/jumps.h"
#include "vim/letters.h"
#include "vim/lines.h"
#include "vim/motions.h"
#include "vim/scratch.h"
#include "vim/structs.h"
#include "vim/targets.h"

#include <stdbool.h>
#include <stddef.h>
#include <stdint.h>

/// The same jump to the other side.
static uint32_t targets_far_turn(uint32_t command) {
    BK_ASSERT(command == 'f' || command == 'F' || command == 't' || command == 'T');
    const uint32_t other = command ^ 0x20U;
    BK_ASSERT(other == 'f' || other == 'F' || other == 't' || other == 'T');
    return other;
}

bool bk_vim_target_letter(bk_vim_window *window, const bk_vim_move *move, bk_vim_target *target) {
    struct blk_vim *vim = window->vim;
    uint32_t command = move->command;
    bk_vim_letter letter = move->whole != NULL ? *move->whole : bk_vim_letter_of(move->letter);
    const bool is_again = move->motion != BK_VIM_MOTION_FIND;
    if (is_again) {
        if (vim->find_command == 0) return false;
        letter = vim->find_letter;
        command = move->motion == BK_VIM_MOTION_FIND_BACK ? targets_far_turn(vim->find_command)
                                                          : vim->find_command;
    } else {
        vim->find_command = command;
        vim->find_letter = letter;
    }
    const bk_vim_find find = {.letter = &letter,
        .count = move->count == 0 ? 1U : move->count,
        .is_forward = command == 'f' || command == 't',
        .is_till = command == 't' || command == 'T',
        .is_again = is_again};
    BK_ASSERT(find.count > 0);
    const bool is_found = vim->finds_lines ? bk_vim_find_letter_lines(window, &target->place, &find)
                                           : bk_vim_find_letter(window, &target->place, &find);
    if (!is_found) return false;
    window->find_letter = letter.point;
    window->is_finding = true;
    const bk_vim_event event = {.kind = BLK_VIM_EVENT_FIND,
        .window = window->id,
        .letter = letter.point,
        .count = find.is_forward ? 1U : 0U};
    (void)bk_vim_event_add(vim, &event, (bk_vim_text){0}, (bk_vim_text){0});
    target->reach = find.is_forward ? BK_VIM_INCLUSIVE : BK_VIM_EXCLUSIVE;
    BK_ASSERT(target->place.row <= bk_vim_row_last(window));
    return true;
}

/// `[(`, `[{`, `[m`, `[M`, `[*` and `[#`.
static bool targets_far_bracket(
    const bk_vim_window *window, const bk_vim_move *move, bk_vim_target *target) {
    bk_vim_jump jump = BK_VIM_JUMP_CONDITION;
    BK_ASSERT(move->motion == BK_VIM_MOTION_BRACKET);
    switch (move->letter) {
    case '(':
    case ')':
        jump = BK_VIM_JUMP_ROUND;
        break;
    case '{':
    case '}':
        jump = BK_VIM_JUMP_CURLY;
        break;
    case 'm':
        jump = BK_VIM_JUMP_METHOD;
        break;
    case 'M':
        jump = BK_VIM_JUMP_METHOD_END;
        break;
    case '*':
    case '/':
        jump = BK_VIM_JUMP_COMMENT;
        break;
    default:
        BK_ASSERT(move->letter == '#');
        break;
    }
    target->is_jump = true;
    if (jump == BK_VIM_JUMP_CONDITION) target->reach = BK_VIM_BY_LINES;
    const uint32_t count = move->count == 0 ? 1U : move->count;
    return bk_vim_find_jump(window, &target->place, jump, move->is_forward, count);
}

bool bk_vim_target_text(
    const bk_vim_window *window, const bk_vim_move *move, bk_vim_target *target) {
    const uint32_t count = move->count == 0 ? 1U : move->count;
    BK_ASSERT(count > 0);
    target->is_jump = true;
    target->is_big = move->motion != BK_VIM_MOTION_SECTION;
    if (move->motion == BK_VIM_MOTION_BRACKET) {
        target->is_big = false;
        return targets_far_bracket(window, move, target);
    }
    if (move->motion == BK_VIM_MOTION_MATCH) {
        bool is_condition = false;
        if (!bk_vim_find_match(window, &target->place, &is_condition)) return false;
        target->reach = is_condition ? BK_VIM_BY_LINES : BK_VIM_INCLUSIVE;
        return true;
    }
    if (move->motion == BK_VIM_MOTION_SENTENCE || move->motion == BK_VIM_MOTION_SENTENCE_BEFORE) {
        const bool is_forward = move->motion == BK_VIM_MOTION_SENTENCE;
        if (!bk_vim_find_sentence(window, &target->place, is_forward, count)) return false;
        const uint32_t size = bk_vim_line_size(window, target->place.row);
        if (move->op != BK_VIM_OP_NONE && size > 0 && target->place.column == size) {
            // The end of the text is its last letter, as for `w`: `dv)` leaves it.
            target->place.column = bk_vim_last_column(window, target->place.row);
            target->reach = BK_VIM_INCLUSIVE;
        }
        return true;
    }
    bk_vim_paragraph paragraph = {
        .count = count, .is_forward = move->motion == BK_VIM_MOTION_PARAGRAPH};
    if (move->motion == BK_VIM_MOTION_SECTION) {
        paragraph.is_forward = move->is_forward;
        paragraph.section = move->is_closing ? '}' : '{';
        // After an operator, `]]` also stops under a `}`.
        paragraph.with_ends = move->op != BK_VIM_OP_NONE && move->is_forward && !move->is_closing;
    }
    if (!bk_vim_find_paragraph(window, &target->place, &paragraph)) return false;
    if (paragraph.is_inclusive) target->reach = BK_VIM_INCLUSIVE;
    if (move->motion == BK_VIM_MOTION_SECTION && move->op == BK_VIM_OP_NONE) {
        // The end of the text is only for an operator.
        target->place.column = bk_vim_first_column(window, target->place.row);
    }
    BK_ASSERT(target->place.row <= bk_vim_row_last(window));
    return true;
}

bool bk_vim_target_mark(bk_vim_window *window, const bk_vim_move *move, bk_vim_target *target) {
    const uint32_t mark = bk_vim_letter_mark(window, move->letter);
    if (mark == BK_VIM_NOWHERE) {
        bk_vim_fail(window, BK_VIM_TEXT("E20: Mark not set"), (bk_vim_text){0});
        return false;
    }
    const uint32_t size = bk_vim_size(window);
    const bk_vim_place place = bk_vim_place_of(window, mark < size ? mark : size);
    target->is_jump = true;
    target->is_big = move->motion != BK_VIM_MOTION_MARK_LINE; // `dv'a` in a line is a small one.
    target->place = bk_vim_in_line(window, place);
    if (move->motion == BK_VIM_MOTION_MARK_LINE) {
        target->reach = BK_VIM_BY_LINES;
        target->place.column = bk_vim_first_column(window, place.row);
    } else if (move->op != BK_VIM_OP_NONE && window->insert.one_command == 0) {
        // One after the end of its line is on the last letter, and an operator leaves that one.
        // After a CTRL-O in an insert the cursor may be after it, so there it is taken too.
        const uint32_t last = bk_vim_last_column(window, place.row);
        if (target->place.column > last) target->place.column = last;
    } else if (move->op == BK_VIM_OP_NONE && window->mode == BK_VIM_NORMAL) {
        bk_vim_insert_goes_on(window, bk_vim_byte_of(window, target->place));
    }
    BK_ASSERT(target->place.row == place.row);
    BK_ASSERT(target->place.column <= bk_vim_line_size(window, place.row));
    return true;
}

bk_vim_target bk_vim_mark_next(
    const bk_vim_window *window, bool is_forward, bool is_exact, uint32_t count) {
    uint32_t at = window->cursor;
    BK_ASSERT(count > 0);
    for (uint32_t left = count; left > 0; left -= 1) {
        uint32_t best = BK_VIM_NOWHERE;
        const uint32_t row = bk_vim_place_of(window, at).row;
        // By lines, all the places of this one are the same.
        const uint32_t first = is_exact ? at : bk_vim_line_start(window, row);
        const uint32_t last = is_exact ? at : bk_vim_line_end(window, row);
        for (uint32_t index = 0; index < BK_VIM_MARKS_SMALL; index += 1) {
            const uint32_t mark = bk_vim_mark_place(window, &window->buffer->marks[index]);
            if (mark == BK_VIM_NOWHERE) continue;
            if (is_forward ? mark <= last : mark >= first) continue;
            const bool is_better = best == BK_VIM_NOWHERE ||
                                   (is_forward ? mark < best : mark > best);
            if (is_better) best = mark;
        }
        if (best == BK_VIM_NOWHERE) break;
        at = best;
    }
    // If there is none it stays there, and the motion is done anyway.
    bk_vim_target target = {.place = bk_vim_in_line(window, bk_vim_place_of(window, at))};
    if (!is_exact) {
        target.reach = BK_VIM_BY_LINES;
        target.place.column = bk_vim_first_column(window, target.place.row);
    }
    BK_ASSERT(target.place.row <= bk_vim_row_last(window));
    return target;
}

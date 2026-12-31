#define BLK_UNSTABLE
#include "vim/screen.h"

#include "base/assert.h"

#include "blinky.h"
#include "vim/edits.h"
#include "vim/lines.h"
#include "vim/near.h"
#include "vim/operators.h"
#include "vim/screen_rows.h"
#include "vim/screen_scroll.h"
#include "vim/structs.h"
#include "vim/targets.h"

#include <stdbool.h>
#include <stddef.h>
#include <stdint.h>

bool bk_vim_screen_is_known(const bk_vim_window *window) {
    bk_vim_screen screen = {0};
    BK_ASSERT(window->buffer != NULL);
    BK_ASSERT(window->cursor <= bk_vim_size(window));
    return bk_vim_screen_get(window, &screen);
}

/// A place of a row, on a letter. As with `j`, an area may have the line break too, and so may an
/// operator after CTRL-O.
static bk_vim_place screen_place(const bk_vim_window *window, bk_vim_place place) {
    BK_ASSERT(place.row <= bk_vim_row_last(window));
    BK_ASSERT(place.column <= bk_vim_line_size(window, place.row));
    const bool past_end = bk_vim_is_visual(window->mode) || window->insert.one_command != 0;
    return past_end ? bk_vim_in_line(window, place) : bk_vim_on_letter(window, place);
}

/// `gj` and `gk`. One that fails keeps the rows that it went.
static bool screen_find_row(bk_vim_window *window, const bk_vim_move *move, bk_vim_target *target) {
    const uint32_t before = window->cursor;
    const uint32_t count = move->count == 0 ? 1U : move->count;
    BK_ASSERT(move->motion <= BK_VIM_MOTION_SCREEN_UP);
    const bool is_down = move->motion == BK_VIM_MOTION_SCREEN_DOWN;
    const bool is_done = bk_vim_screen_go(
        window, (bk_vim_screen_rows_move){.count = count, .is_down = is_down, .is_each = true});
    target->place = screen_place(window, bk_vim_place_of(window, window->cursor));
    if (!is_done) {
        window->cursor = bk_vim_byte_of(window, target->place);
        return false;
    }
    window->cursor = before;
    target->reach = window->want == BK_VIM_COLUMN_MAX ? BK_VIM_INCLUSIVE : BK_VIM_EXCLUSIVE;
    target->wants = BK_VIM_WANTS_OLD;
    BK_ASSERT(window->cursor <= bk_vim_size(window));
    return true;
}

/// `g0` and the others without a screen: the whole line is a row.
static bool screen_find_in_line(
    const bk_vim_window *window, const bk_vim_move *move, bk_vim_target *target) {
    const uint32_t row = target->place.row;
    uint32_t *column = &target->place.column;
    BK_ASSERT(row <= bk_vim_row_last(window));
    BK_ASSERT(target->reach == BK_VIM_EXCLUSIVE);
    if (move->motion == BK_VIM_MOTION_ROW_START) {
        *column = 0;
    } else if (move->motion == BK_VIM_MOTION_ROW_LETTER) {
        *column = bk_vim_first_column(window, row);
    } else if (move->motion == BK_VIM_MOTION_ROW_MIDDLE) {
        const uint32_t columns = bk_vim_columns_in(window, row);
        *column = bk_vim_column_byte(window, row, columns / 2U, false);
    } else {
        *column = bk_vim_last_column(window, row);
        target->reach = BK_VIM_INCLUSIVE;
        target->wants = BK_VIM_WANTS_END;
    }
    return true;
}

/// `g$`. Without a count, the column that it leaves is the one of its letter.
static bool screen_find_end(
    bk_vim_window *window, const bk_vim_screen *screen, uint32_t count, bk_vim_target *target) {
    const uint32_t before = window->cursor;
    BK_ASSERT(count > 0);
    // Where it cannot go so far down it fails, but the cursor goes to the last one that it can.
    const bk_vim_screen_rows_move under = {.count = count - 1U, .is_down = true, .is_each = true};
    const bool is_done = count == 1 || bk_vim_screen_go(window, under);
    const bk_vim_place at = bk_vim_place_of(window, window->cursor);
    window->cursor = before;
    target->place.row = at.row;
    target->place.column = bk_vim_screen_column_by(screen, at, screen->columns - 1U);
    target->reach = BK_VIM_INCLUSIVE;
    target->wants = BK_VIM_WANTS_OLD;
    BK_ASSERT(target->place.column <= bk_vim_line_size(window, at.row));
    // With a count, `j` and `gj` stay at the end from then on, as after `$`.
    window->want = count > 1 ? BK_VIM_COLUMN_MAX : bk_vim_columns_at(window, target->place);
    window->wants_again = false;
    if (!is_done) window->cursor = bk_vim_byte_of(window, target->place);
    return is_done;
}

/// `g0`, `g^`, `gm` and `g$`.
static bool screen_find_in_row(
    bk_vim_window *window, const bk_vim_move *move, bk_vim_target *target) {
    bk_vim_screen screen = {0};
    if (!bk_vim_screen_get(window, &screen)) return screen_find_in_line(window, move, target);
    const uint32_t count = move->count == 0 ? 1U : move->count;
    if (move->motion == BK_VIM_MOTION_ROW_END) {
        return screen_find_end(window, &screen, count, target);
    }
    const uint32_t row = target->place.row;
    const bool is_middle = move->motion == BK_VIM_MOTION_ROW_MIDDLE;
    uint32_t at = bk_vim_screen_column_by(
        &screen, target->place, is_middle ? screen.columns / 2U : 0U);
    bk_vim_near line = bk_vim_near_open(window, row);
    BK_ASSERT(at <= line.size);
    if (move->motion == BK_VIM_MOTION_ROW_LETTER) {
        while (at + 1U < line.size && bk_vim_near_is_blank(&line, at)) {
            at = bk_vim_near_after(&line, at);
        }
    }
    target->place = screen_place(window, (bk_vim_place){.row = row, .column = at});
    BK_ASSERT(target->reach == BK_VIM_EXCLUSIVE);
    return true;
}

/// The line in the middle of the ones that are seen.
static uint32_t screen_middle(const bk_vim_screen *screen, bk_vim_screen_end end) {
    const uint32_t half = (screen->rows - end.empty + 1U) / 2U;
    uint32_t line = screen->top;
    uint32_t used = 0;
    BK_ASSERT(screen->top < screen->lines);
    while (used < half) {
        const uint32_t next = bk_vim_screen_next(screen, line);
        used += bk_vim_screen_rows_all(screen, line);
        if (next >= screen->lines || used >= half) break;
        line = next;
    }
    if (line > screen->top && used > screen->rows) line = bk_vim_screen_before(screen, line);
    BK_ASSERT(line < screen->lines);
    return line;
}

/// `H` and `L` with a count: `more` lines from an end of the screen, whose lines that are seen
/// whole end before `end`. What is folded is one line, as in Vim, and then it goes to no line that
/// is not on the screen. Without folds it goes on by lines out of it.
static uint32_t screen_counted(
    const bk_vim_screen *screen, uint32_t end, uint32_t more, bool is_down) {
    const uint32_t before = bk_vim_screen_before(screen, end);
    const uint32_t last = before > screen->top ? before : screen->top;
    const uint32_t other = is_down ? last : screen->top;
    bool has_folds = end > last + 1U;
    uint32_t row = is_down ? screen->top : last;
    uint32_t left = more;
    BK_ASSERT(more > 0);
    while (left > 0 && row != other) { // Each one has a row on the screen.
        const uint32_t next = is_down ? bk_vim_screen_next(screen, row)
                                      : bk_vim_screen_before(screen, row);
        has_folds = has_folds || next != (is_down ? row + 1U : row - 1U);
        row = next;
        left -= 1;
    }
    BK_ASSERT(row >= screen->top);
    if (left == 0 || has_folds) return row;
    if (is_down) return left < screen->lines - 1U - row ? row + left : screen->lines - 1U;
    return left < row ? row - left : 0U;
}

/// `H`, `M` and `L`.
static bool screen_find_line(
    bk_vim_window *window, const bk_vim_move *move, bk_vim_target *target) {
    bk_vim_screen screen = {0};
    if (!bk_vim_screen_get(window, &screen)) return false;
    const bk_vim_screen_end end = bk_vim_screen_bottom(&screen);
    const uint32_t more = move->count == 0 ? 0U : move->count - 1U;
    uint32_t row = screen.top;
    if (move->motion == BK_VIM_MOTION_SCREEN_MIDDLE) {
        row = screen_middle(&screen, end);
    } else if (more > 0) {
        row = screen_counted(&screen, end.line, more, move->motion == BK_VIM_MOTION_SCREEN_TOP);
    } else if (move->motion != BK_VIM_MOTION_SCREEN_TOP) {
        // Of a closed fold, its first line, as with a count: the others are not seen.
        row = end.line > 0 ? bk_vim_screen_before(&screen, end.line) : 0U;
    }
    BK_ASSERT(row < screen.lines);
    if (move->op == BK_VIM_OP_NONE) row = bk_vim_screen_correct(&screen, row);
    const bool goes_to_letter = window->vim->options.starts_line;
    const uint32_t want = bk_vim_want(window);
    target->place.row = row;
    target->place.column = goes_to_letter ? bk_vim_first_column(window, row)
                                          : bk_vim_row_column(window, row, want);
    target->reach = BK_VIM_BY_LINES;
    target->is_jump = true;
    target->wants = goes_to_letter ? BK_VIM_WANTS_PLACE : BK_VIM_WANTS_OLD;
    BK_ASSERT(target->place.column <= bk_vim_line_size(window, row));
    return true;
}

bool bk_vim_screen_find(bk_vim_window *window, const bk_vim_move *move, bk_vim_target *target) {
    if (window->is_screen_late) bk_vim_screen_follow(window);
    BK_ASSERT(move->motion >= BK_VIM_MOTION_SCREEN_DOWN);
    BK_ASSERT(target->place.row <= bk_vim_row_last(window));
    if (move->motion <= BK_VIM_MOTION_SCREEN_UP) return screen_find_row(window, move, target);
    if (move->motion <= BK_VIM_MOTION_ROW_MIDDLE) return screen_find_in_row(window, move, target);
    return screen_find_line(window, move, target);
}

/// Until the cursor, the first line or the text change, the window stays as it is.
static void screen_keep(bk_vim_window *window, const bk_vim_screen *screen, uint32_t row) {
    BK_ASSERT(row < screen->lines);
    window->screen_row = row;
    window->screen_top = screen->top;
    window->screen_version = bk_vim_version(window);
    window->is_screen_known = true;
    BK_ASSERT(window->screen_top < screen->lines);
}

/// The last line up to the one of the cursor that ends inside of the window.
static uint32_t screen_last_whole(const bk_vim_screen *screen, uint32_t row) {
    const uint32_t end = bk_vim_screen_bottom(screen).line;
    BK_ASSERT(row < screen->lines);
    if (row < end) return row;
    const uint32_t last = bk_vim_screen_before(screen, end);
    BK_ASSERT(last < screen->lines);
    return last > screen->top ? last : screen->top;
}

/// The first line of the screen after going some lines down or up. A closed fold is one.
static uint32_t screen_top_after(const bk_vim_screen *screen, uint32_t count, bool is_down) {
    const uint32_t end = is_down ? bk_vim_screen_before(screen, screen->lines) : screen->first;
    uint32_t top = screen->top;
    BK_ASSERT(screen->first <= top);
    BK_ASSERT(end < screen->lines);
    if (top == end || count >= (is_down ? screen->lines - top : top - end)) return end;
    for (uint32_t passed = 0; passed < count && top != end; passed += 1) {
        top = is_down ? bk_vim_screen_next(screen, top) : bk_vim_screen_before(screen, top);
    }
    return top;
}

bool bk_vim_screen_lines(bk_vim_window *window, uint32_t count, bool is_down) {
    if (window->is_screen_late) bk_vim_screen_follow(window);
    bk_vim_screen screen = {0};
    BK_ASSERT(count > 0);
    if (!bk_vim_screen_get(window, &screen)) return true;
    const uint32_t want = bk_vim_want(window);
    const uint32_t before = bk_vim_place_of(window, window->cursor).row;
    const uint32_t top = screen.top;
    const uint32_t last = bk_vim_screen_before(&screen, screen.lines);
    uint32_t row = before;
    screen.top = screen_top_after(&screen, count, is_down);
    if (is_down) {
        if (row < screen.top) row = screen.top;
    } else {
        row = screen_last_whole(&screen, row);
    }
    const bool has_off = window->options.scroll_off > 0;
    if (has_off) {
        row = bk_vim_screen_correct(&screen, row);
        if (screen.top == top) { // At least the cursor moves.
            if (is_down && row <= before && row < last) row = bk_vim_screen_next(&screen, row);
            if (!is_down && row >= before && top != screen.first && row > 0) {
                row = bk_vim_screen_before(&screen, row);
            }
        }
    }
    bk_vim_screen_set(&screen, screen.top);
    if (row != before) {
        window->cursor = bk_vim_line_start(window, row) + bk_vim_row_column(window, row, want);
    }
    if (has_off) screen_keep(window, &screen, row);
    BK_ASSERT(window->cursor <= bk_vim_size(window));
    return screen.top != top;
}

/// The rows of a line near the edge, or too many if there is no such line.
static uint32_t screen_edge(const bk_vim_screen *screen, uint32_t edge, bool is_down, uint32_t at) {
    BK_ASSERT(at < 4);
    BK_ASSERT(edge < screen->lines);
    if (is_down ? edge < at : at >= screen->lines - edge) return UINT16_MAX;
    return bk_vim_screen_rows(screen, is_down ? edge - at : edge + at);
}

/// `get_scroll_overlap`: the rows of a page. Two lines of the old one stay, or fewer if they are
/// long.
static uint32_t screen_page_rows(const bk_vim_screen *screen, bool is_down) {
    const uint32_t least = screen->rows > 2U ? screen->rows - 2U : 0U;
    const uint32_t end = bk_vim_screen_bottom(screen).line;
    BK_ASSERT(screen->rows > 0);
    if (is_down ? end >= screen->lines : screen->top <= screen->first) return least + 2U;
    const uint32_t edge = is_down ? end : screen->top - 1U;
    uint32_t rows[4] = {0};
    for (uint32_t at = 0; at < 4U; at += 1) rows[at] = screen_edge(screen, edge, is_down, at);
    if (rows[0] > least || rows[1] + rows[0] > least) return least + 2U;
    if (rows[2] + rows[1] > least) return least + 2U;
    const bool is_long = rows[3] + rows[2] + rows[1] > least || rows[2] + rows[1] + rows[0] > least;
    BK_ASSERT(end > screen->top || !is_down);
    return is_long ? least + 1U : least;
}

/// Scrolls so many rows, and then until a line starts. How many rows the cursor has to go.
static uint32_t screen_scroll_rows(bk_vim_screen *screen, bool is_down, uint32_t count) {
    const uint32_t top = screen->top;
    bk_vim_screen_spot spot = {.line = top};
    (void)bk_vim_screen_walk(screen, &spot, count, is_down);
    BK_ASSERT(spot.line < screen->lines);
    screen->top = spot.line;
    if (spot.part == 0) return count;
    const uint32_t lines = is_down ? spot.line - top : top - spot.line;
    const bool ends_down = lines > (is_down ? 0U : 1U) ? !is_down : is_down;
    uint32_t rest = spot.part;
    if (ends_down) {
        rest = bk_vim_screen_rows_all(screen, spot.line) - spot.part;
        const uint32_t next = bk_vim_screen_next(screen, spot.line);
        if (next < screen->lines) screen->top = next;
    }
    BK_ASSERT(rest > 0);
    if (ends_down == is_down) return count + rest;
    return count > rest ? count - rest : 0U;
}

/// How many of so many rows there are after the last one of the window.
static uint32_t screen_rows_under(const bk_vim_screen *screen, uint32_t count) {
    uint32_t used = 0;
    uint32_t line = screen->top;
    BK_ASSERT(count <= screen->rows);
    while (line < screen->lines && used < screen->rows + count) {
        used += bk_vim_screen_rows_all(screen, line);
        line = bk_vim_screen_next(screen, line);
    }
    const uint32_t under = used > screen->rows ? used - screen->rows : 0U;
    BK_ASSERT(line > screen->top);
    return under < count ? under : count;
}

/// CTRL-D and CTRL-U. A count is the new `'scroll'`.
static bool screen_half(
    bk_vim_window *window, bk_vim_screen *screen, uint32_t count, bool is_down) {
    uint32_t *scroll = &window->options.scroll;
    if (count > 0) *scroll = count < screen->rows ? count : screen->rows;
    const uint32_t half = screen->rows > 1U ? screen->rows / 2U : 1U;
    uint32_t rows = *scroll == 0 ? half : *scroll;
    if (rows > screen->rows) rows = screen->rows;
    const uint32_t top = screen->top;
    BK_ASSERT(rows > 0);
    // The text does not go over the end of the window, but the cursor goes all the rows.
    uint32_t turns = rows;
    if (is_down) rows = screen_rows_under(screen, rows);
    turns -= rows;
    if (rows > 0) turns += screen_scroll_rows(screen, is_down, rows);
    bk_vim_screen_set(screen, screen->top);
    // As many rows as the text went, whatever they have.
    const bk_vim_screen_rows_move move = {.count = turns, .is_down = is_down};
    if (turns > 0) (void)bk_vim_screen_go(window, move);
    BK_ASSERT(window->cursor <= bk_vim_size(window));
    return screen->top != top;
}

/// CTRL-F and CTRL-B.
static bool screen_whole(
    bk_vim_window *window, bk_vim_screen *screen, uint32_t count, bool is_down) {
    const uint32_t top = screen->top;
    const uint64_t rows = (uint64_t)count * screen_page_rows(screen, is_down);
    BK_ASSERT(count > 0);
    (void)screen_scroll_rows(screen, is_down, rows < INT32_MAX ? (uint32_t)rows : INT32_MAX);
    bk_vim_screen_set(screen, screen->top);
    if (screen->top == top) return false;
    const uint32_t end = bk_vim_screen_bottom(screen).line;
    const uint32_t last = end > screen->top ? bk_vim_screen_before(screen, end) : screen->top;
    window->cursor = bk_vim_line_start(window, is_down ? screen->top : last);
    BK_ASSERT(window->cursor <= bk_vim_size(window));
    return true;
}

/// The same without a screen: a page is a line, and half of one is `'scroll'`.
static bool screen_page_of_lines(
    bk_vim_window *window, uint32_t count, bool is_down, bool is_half) {
    if (is_half && count > 0) window->options.scroll = count;
    const uint32_t asked = is_half ? window->options.scroll : count;
    const uint32_t lines = asked == 0 ? 1U : asked;
    const uint32_t last = bk_vim_row_last(window);
    uint32_t row = bk_vim_place_of(window, window->cursor).row;
    BK_ASSERT(row <= last);
    if (is_down ? row == last : row == 0) return false;
    if (is_down) {
        row = lines < last - row ? row + lines : last;
    } else {
        row = lines < row ? row - lines : 0U;
    }
    window->cursor = bk_vim_byte_on_letter(
        window, (bk_vim_place){.row = row, .column = bk_vim_first_column(window, row)});
    window->wants_again = true;
    BK_ASSERT(window->cursor <= bk_vim_size(window));
    return true;
}

bool bk_vim_screen_page(bk_vim_window *window, uint32_t count, bool is_down, bool is_half) {
    if (window->is_screen_late) bk_vim_screen_follow(window);
    bk_vim_screen screen = {0};
    if (!bk_vim_screen_get(window, &screen)) {
        return screen_page_of_lines(window, count, is_down, is_half);
    }
    const uint32_t before = window->cursor;
    BK_ASSERT(before <= bk_vim_size(window));
    const bool is_moved = is_half ? screen_half(window, &screen, count, is_down)
                                  : screen_whole(window, &screen, count, is_down);
    uint32_t row = bk_vim_place_of(window, window->cursor).row;
    if (window->options.scroll_off > 0) {
        const uint32_t corrected = bk_vim_screen_correct(&screen, row);
        if (corrected != row) window->cursor = bk_vim_line_start(window, corrected);
        if (corrected != row) screen_keep(window, &screen, corrected);
        row = corrected;
    }
    if (!is_moved && window->cursor == before) return false;
    const uint32_t want = bk_vim_want(window);
    uint32_t column = bk_vim_first_column(window, row);
    if (window->vim->options.starts_line) {
        window->wants_again = true;
    } else {
        column = bk_vim_row_column(window, row, want);
    }
    window->cursor = bk_vim_line_start(window, row) + column;
    BK_ASSERT(window->cursor <= bk_vim_size(window));
    return true;
}

void bk_vim_screen_put(bk_vim_window *window, bk_vim_screen_place place) {
    if (window->is_screen_late) bk_vim_screen_follow(window);
    bk_vim_screen screen = {0};
    BK_ASSERT(place <= BK_VIM_SCREEN_BOTTOM);
    if (!bk_vim_screen_get(window, &screen)) return;
    const uint32_t row = bk_vim_place_of(window, window->cursor).row;
    BK_ASSERT(row < screen.lines);
    if (place == BK_VIM_SCREEN_TOP) {
        bk_vim_screen_top_at(&screen, row, true);
    } else if (place == BK_VIM_SCREEN_MIDDLE) {
        bk_vim_screen_middle_at(&screen, row, true, false);
    } else {
        bk_vim_screen_bottom_at(&screen, row, true);
    }
    bk_vim_screen_set(&screen, screen.top);
}

void bk_vim_screen_follow_key(bk_vim_window *window, bool is_typed) {
    const struct blk_vim *vim = window->vim;
    BK_ASSERT(window->buffer != NULL);
    window->is_screen_late = !is_typed && (vim->typeahead.count > 0 || vim->frames_count > 0);
    if (!window->is_screen_late) bk_vim_screen_follow(window);
    BK_ASSERT(!is_typed || !window->is_screen_late);
}

void bk_vim_screen_follow(bk_vim_window *window) {
    bk_vim_screen screen = {0};
    window->is_screen_late = false;
    BK_ASSERT(window->cursor <= bk_vim_size(window));
    if (!bk_vim_screen_get(window, &screen)) return;
    const uint32_t row = bk_vim_place_of(window, window->cursor).row;
    BK_ASSERT(row < screen.lines);
    if (window->is_screen_known && window->screen_row == row && window->screen_top == screen.top &&
        window->screen_version == bk_vim_version(window)) {
        return;
    }
    window->is_screen_known = false;
    const bool is_moved = bk_vim_screen_fit(&screen, row);
    // One that the app left between two rows stays there while the cursor is seen.
    const bool is_cut = screen.is_moved && !bk_vim_screen_sees(&screen, window->cursor);
    if (is_moved || is_cut) bk_vim_screen_set(&screen, screen.top);
}

void bk_vim_screen_reveal(const bk_vim_window *window) {
    BK_ASSERT(window->buffer != NULL);
    BK_ASSERT(window->cursor <= bk_vim_size(window));
    if (window->view == NULL) return;
    // Without the widths, the next frame that has them does it.
    (void)blk_view_reveal(
        window->view, window->cursor, window->cursor, BLK_REVEAL_NEAREST, BLK_REVEAL_IS_MINIMAL);
}

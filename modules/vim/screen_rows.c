#define BLK_UNSTABLE
#include "vim/screen_rows.h"

#include "base/assert.h"

#include "blinky.h"
#include "vim/lines.h"
#include "vim/operators.h"
#include "vim/scratch.h"
#include "vim/structs.h"
#include "vim/targets.h"

#include <stdbool.h>
#include <stddef.h>
#include <stdint.h>

static blk_view_box screen_rows_box(const bk_vim_window *window, uint32_t place) {
    blk_view_box box = {.size = sizeof(box)};
    BK_ASSERT(window->view != NULL);
    BK_ASSERT(place <= bk_vim_size(window));
    // Without the width of some letter, everything is in the first row.
    (void)blk_view_box_get(window->view, place, 0, &box);
    return box;
}

bool bk_vim_screen_get(const bk_vim_window *window, bk_vim_screen *screen) {
    blk_view_info info = {.size = sizeof(info)};
    blk_view_hit hit = {.size = sizeof(hit)};
    BK_ASSERT(window->buffer != NULL);
    if (window->view == NULL) return false;
    if (blk_view_info_get(window->view, &info) != BLK_OK || info.rows_seen == 0) return false;
    if (blk_view_hit_get(window->view, 0, 0, &hit) != BLK_OK) return false;
    const uint32_t columns = info.wrap_column > 0 ? info.wrap_column : info.columns_seen;
    *screen = (bk_vim_screen){.window = window,
        .rows = info.rows_seen,
        .columns = columns > 0 ? columns : 1U,
        .top = hit.line,
        .lines = bk_vim_rows(window),
        .rows_all = info.rows_count,
        .left = info.scroll_left};
    BK_ASSERT(screen->top < screen->lines);
    const uint32_t start = bk_vim_line_start(window, screen->top);
    screen->is_moved = screen_rows_box(window, start).top != info.scroll_top;
    return true;
}

void bk_vim_screen_set(bk_vim_screen *screen, uint32_t top) {
    const bk_vim_window *window = screen->window;
    BK_ASSERT(screen->lines > 0);
    screen->top = top < screen->lines ? top : screen->lines - 1U;
    const uint32_t start = bk_vim_line_start(window, screen->top);
    // It may stay where it was if a width is missing: the next key tries again.
    (void)blk_view_scroll_set(window->view, screen_rows_box(window, start).top, screen->left);
    screen->is_moved = false;
    BK_ASSERT(screen->top < screen->lines);
}

/// A line that is folded is where the one before it ends.
uint32_t bk_vim_screen_first(const bk_vim_screen *screen, uint32_t line) {
    BK_ASSERT(line < screen->lines);
    BK_ASSERT(screen->rows_all > 0);
    return screen_rows_box(screen->window, bk_vim_line_start(screen->window, line)).row;
}

static uint32_t screen_rows_last(const bk_vim_screen *screen, uint32_t line) {
    BK_ASSERT(line < screen->lines);
    BK_ASSERT(screen->rows_all > 0);
    return screen_rows_box(screen->window, bk_vim_line_end(screen->window, line)).row;
}

static bool screen_rows_is_folded(const bk_vim_screen *screen, uint32_t line) {
    BK_ASSERT(line < screen->lines);
    BK_ASSERT(screen->window->view != NULL);
    return line > 0 && screen_rows_last(screen, line - 1U) == bk_vim_screen_first(screen, line);
}

uint32_t bk_vim_screen_rows_all(const bk_vim_screen *screen, uint32_t line) {
    BK_ASSERT(line < screen->lines);
    BK_ASSERT(screen->rows > 0);
    if (screen_rows_is_folded(screen, line)) return 0;
    return screen_rows_last(screen, line) - bk_vim_screen_first(screen, line) + 1U;
}

/// The first line that starts in a row or after it.
static uint32_t screen_rows_line(const bk_vim_screen *screen, uint32_t row) {
    uint32_t low = 0;
    uint32_t high = screen->lines;
    BK_ASSERT(screen->lines > 0);
    while (low < high) {
        const uint32_t middle = low + ((high - low) / 2U);
        if (bk_vim_screen_first(screen, middle) >= row) {
            high = middle;
        } else {
            low = middle + 1U;
        }
    }
    BK_ASSERT(low <= screen->lines);
    return low;
}

uint32_t bk_vim_screen_line_at(const bk_vim_screen *screen, uint32_t row) {
    BK_ASSERT(screen->rows_all > 0);
    // The one before the first line that starts after that row, without the folded ones.
    uint32_t line = screen_rows_line(screen, row + 1U);
    if (line > 0) line -= 1;
    if (screen_rows_is_folded(screen, line)) {
        line = screen_rows_line(screen, bk_vim_screen_first(screen, line));
    }
    BK_ASSERT(line < screen->lines);
    return line;
}

uint32_t bk_vim_screen_next(const bk_vim_screen *screen, uint32_t line) {
    const uint32_t next = line + 1U;
    BK_ASSERT(line < screen->lines);
    if (next >= screen->lines || !screen_rows_is_folded(screen, next)) return next;
    const uint32_t row = bk_vim_screen_first(screen, next) + 1U;
    BK_ASSERT(row > 0);
    return row >= screen->rows_all ? screen->lines : bk_vim_screen_line_at(screen, row);
}

uint32_t bk_vim_screen_before(const bk_vim_screen *screen, uint32_t line) {
    BK_ASSERT(line <= screen->lines);
    BK_ASSERT(screen->rows_all > 0);
    if (line == 0) return 0;
    if (line < screen->lines && !screen_rows_is_folded(screen, line - 1U)) return line - 1U;
    return bk_vim_screen_line_at(screen, bk_vim_screen_first(screen, line - 1U));
}

uint32_t bk_vim_screen_rows(const bk_vim_screen *screen, uint32_t line) {
    const uint32_t rows = bk_vim_screen_rows_all(screen, line);
    BK_ASSERT(screen->rows > 0);
    BK_ASSERT(line < screen->lines);
    return rows < screen->rows ? rows : screen->rows;
}

bk_vim_screen_end bk_vim_screen_bottom(const bk_vim_screen *screen) {
    uint32_t used = 0;
    uint32_t line = screen->top;
    BK_ASSERT(screen->top < screen->lines);
    while (line < screen->lines) {
        const uint32_t rows = bk_vim_screen_rows_all(screen, line);
        if (used + rows > screen->rows) break;
        used += rows;
        line = bk_vim_screen_next(screen, line);
    }
    BK_ASSERT(used <= screen->rows);
    return (bk_vim_screen_end){.line = line, .empty = screen->rows - used};
}

bool bk_vim_screen_sees(const bk_vim_screen *screen, uint32_t place) {
    blk_view_info info = {.size = sizeof(info)};
    BK_ASSERT(screen->window->view != NULL);
    BK_ASSERT(screen->rows > 0);
    if (blk_view_info_get(screen->window->view, &info) != BLK_OK) return true;
    const blk_view_box box = screen_rows_box(screen->window, place);
    const uint64_t seen = (uint64_t)screen->rows * box.height;
    return box.top >= info.scroll_top && box.top + box.height <= info.scroll_top + seen;
}

uint32_t bk_vim_screen_part(const bk_vim_screen *screen, bk_vim_place place) {
    const uint32_t first = bk_vim_screen_first(screen, place.row);
    const uint32_t row = screen_rows_box(screen->window, bk_vim_byte_of(screen->window, place)).row;
    BK_ASSERT(place.row < screen->lines);
    BK_ASSERT(row >= first);
    return row - first;
}

/// The first byte of a line that is in one of its rows or after it, or the end of the line.
static uint32_t screen_rows_byte(const bk_vim_screen *screen, uint32_t line, uint32_t part) {
    const bk_vim_text text = bk_vim_line(screen->window, line);
    const uint32_t start = bk_vim_line_start(screen->window, line);
    const uint32_t wanted = bk_vim_screen_first(screen, line) + part;
    uint32_t low = 0;
    uint32_t high = text.size;
    if (part == 0) return 0;
    while (low < high) {
        uint32_t middle = low + ((high - low) / 2U);
        while (middle > low && (text.bytes[middle] & 0xC0U) == 0x80U) middle -= 1;
        BK_ASSERT(middle < high);
        if (screen_rows_box(screen->window, start + middle).row >= wanted) {
            high = middle;
        } else {
            low = middle + 1U;
            while (low < high && (text.bytes[low] & 0xC0U) == 0x80U) low += 1;
        }
    }
    BK_ASSERT(high <= text.size);
    return high;
}

bk_vim_screen_letters bk_vim_screen_letters_of(
    const bk_vim_screen *screen, uint32_t line, uint32_t part) {
    const uint32_t rows = bk_vim_screen_rows_all(screen, line);
    BK_ASSERT(line < screen->lines);
    BK_ASSERT(part == 0 || part < rows);
    const bool is_last = part + 1U >= rows;
    return (bk_vim_screen_letters){.start = screen_rows_byte(screen, line, part),
        .end = is_last ? bk_vim_line_size(screen->window, line)
                       : screen_rows_byte(screen, line, part + 1U),
        .is_last = is_last};
}

uint32_t bk_vim_screen_column(
    const bk_vim_screen *screen, uint32_t line, uint32_t part, uint32_t column) {
    const bk_vim_window *window = screen->window;
    const bk_vim_screen_letters letters = bk_vim_screen_letters_of(screen, line, part);
    const bk_vim_text text = bk_vim_line(window, line);
    const uint32_t tab_size = bk_vim_tab_size(window);
    const uint32_t before = bk_vim_columns_before(text, letters.start, tab_size);
    uint32_t at = letters.start;
    uint32_t columns = 0;
    BK_ASSERT(letters.start <= letters.end);
    while (at < letters.end) {
        const uint32_t next = bk_vim_step_after(text, at);
        columns += bk_vim_letter_columns(text, at, next, before + columns, tab_size);
        if (column < columns) return at;
        at = next;
    }
    const bool past_end = letters.is_last &&
                          bk_vim_row_column(window, line, BK_VIM_COLUMN_MAX) == text.size;
    BK_ASSERT(at <= text.size);
    if (past_end || at == letters.start) return at;
    return bk_vim_step_before(text, at);
}

/// Where a motion by rows is, and the column of the row that it wants.
typedef struct screen_rows_walk {
    uint32_t line;
    uint32_t part;
    uint32_t column;
} screen_rows_walk;

static screen_rows_walk screen_rows_start(const bk_vim_screen *screen, uint32_t want) {
    const bk_vim_window *window = screen->window;
    const bk_vim_place at = bk_vim_place_of(window, window->cursor);
    const bk_vim_text text = bk_vim_line(window, at.row);
    const uint32_t tab_size = bk_vim_tab_size(window);
    screen_rows_walk walk = {.line = at.row, .part = bk_vim_screen_part(screen, at)};
    BK_ASSERT(screen->columns > 0);
    if (want == BK_VIM_COLUMN_MAX) {
        walk.column = screen->columns - 1U;
        return walk;
    }
    const uint32_t column = bk_vim_columns_before(text, at.column, tab_size);
    const uint32_t start = bk_vim_screen_letters_of(screen, at.row, walk.part).start;
    BK_ASSERT(start <= at.column);
    // A column that another motion by rows left counts the rows before as whole ones.
    walk.column = want == column ? column - bk_vim_columns_before(text, start, tab_size)
                                 : want % screen->columns;
    const uint64_t end = (uint64_t)(walk.part + 1U) * screen->columns;
    if (want >= end) walk.column = screen->columns - 1U; // It is after the end of the line.
    return walk;
}

/// Goes some rows. False if the text ends before.
static bool screen_rows_walk_on(
    const bk_vim_screen *screen, screen_rows_walk *walk, uint32_t count, bool is_down) {
    const uint32_t row = bk_vim_screen_first(screen, walk->line) + walk->part;
    const uint32_t most = is_down ? screen->rows_all - 1U - row : row;
    BK_ASSERT(count > 0);
    BK_ASSERT(row < screen->rows_all);
    const uint32_t moved = count < most ? count : most;
    const uint32_t wanted = is_down ? row + moved : row - moved;
    walk->line = bk_vim_screen_line_at(screen, wanted);
    walk->part = wanted - bk_vim_screen_first(screen, walk->line);
    return count <= most;
}

bool bk_vim_screen_go(bk_vim_window *window, uint32_t count, bool is_down) {
    bk_vim_screen screen = {0};
    if (!bk_vim_screen_get(window, &screen)) return false;
    const uint32_t want = bk_vim_want(window);
    screen_rows_walk walk = screen_rows_start(&screen, want);
    const bool is_done = screen_rows_walk_on(&screen, &walk, count, is_down);
    BK_ASSERT(walk.line < screen.lines);
    const uint32_t column = bk_vim_screen_column(&screen, walk.line, walk.part, walk.column);
    window->cursor = bk_vim_line_start(window, walk.line) + column;
    window->want = want == BK_VIM_COLUMN_MAX ? want : (walk.part * screen.columns) + walk.column;
    window->wants_again = false;
    BK_ASSERT(window->cursor <= bk_vim_size(window));
    return is_done;
}

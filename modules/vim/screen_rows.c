#define BLK_UNSTABLE
#include "vim/screen_rows.h"

#include "base/assert.h"

#include "blinky.h"
#include "vim/lines.h"
#include "vim/near.h"
#include "vim/operators.h"
#include "vim/structs.h"
#include "vim/targets.h"

#include <stdbool.h>
#include <stddef.h>
#include <stdint.h>

/// With more rows than these to go, all of the text is measured.
#define SCREEN_ROWS_NEAR 1024U
/// How many times the rows of a line are counted at most. Each one leaves more of it counted.
#define SCREEN_ROWS_TURNS 64U

/// Where a place of a line is. If the width of some letter before it is missing, it is where the
/// line starts, whose row is the same one when it does not wrap. False if that is not known either.
static bool screen_rows_box(
    const bk_vim_window *window, uint32_t line, uint32_t place, blk_view_box *box) {
    BK_ASSERT(window->view != NULL);
    BK_ASSERT(place <= bk_vim_size(window));
    *box = (blk_view_box){.size = sizeof(*box)};
    if (blk_view_box_get(window->view, place, 0, box) == BLK_OK) return true;
    const uint32_t start = bk_vim_line_start(window, line);
    return start != place && blk_view_box_get(window->view, start, 0, box) == BLK_OK;
}

/// The first line that is seen, and all the ones before it are hidden.
static uint32_t screen_rows_line_first(const bk_vim_window *window, uint32_t top) {
    blk_view_hit hit = {.size = sizeof(hit)};
    BK_ASSERT(window->view != NULL);
    BK_ASSERT(top < bk_vim_rows(window));
    if (top == 0) return 0;
    // As far over the screen as it goes, which is the start of the text in one that is not huge.
    const blk_result found = blk_view_hit_get(window->view, 0, INT32_MIN, &hit);
    return found == BLK_OK && hit.row == 0 && hit.line <= top ? hit.line : 0;
}

bool bk_vim_screen_get(const bk_vim_window *window, bk_vim_screen *screen) {
    blk_view_info info = {.size = sizeof(info)};
    blk_view_hit hit = {.size = sizeof(hit)};
    BK_ASSERT(window->buffer != NULL);
    if (window->view == NULL) return false;
    if (blk_view_hit_get(window->view, 0, 0, &hit) != BLK_OK) return false;
    const uint32_t start = bk_vim_line_start(window, hit.line);
    blk_view_box box;
    if (!screen_rows_box(window, hit.line, start, &box)) return false;
    // Last: the others may measure something, and then the screen starts at another height.
    if (blk_view_info_get(window->view, &info) != BLK_OK || info.rows_seen == 0) return false;
    const uint32_t columns = info.wrap_column > 0 ? info.wrap_column : info.columns_seen;
    *screen = (bk_vim_screen){.window = window,
        .rows = info.rows_seen,
        .columns = columns > 0 ? columns : 1U,
        .top = hit.line,
        .first = screen_rows_line_first(window, hit.line),
        .lines = bk_vim_rows(window),
        .left = info.scroll_left,
        .is_moved = box.top != info.scroll_top,
        .wraps = info.wrap_column > 0};
    BK_ASSERT(screen->top < screen->lines);
    BK_ASSERT(screen->first <= screen->top);
    return true;
}

void bk_vim_screen_set(bk_vim_screen *screen, uint32_t top) {
    const bk_vim_window *window = screen->window;
    BK_ASSERT(screen->lines > 0);
    screen->top = top < screen->lines ? top : screen->lines - 1U;
    if (screen->top < screen->first) screen->top = screen->first;
    const uint32_t start = bk_vim_line_start(window, screen->top);
    blk_view_box box;
    // It may stay where it was if a width is missing: the next key tries again.
    if (screen_rows_box(window, screen->top, start, &box)) {
        (void)blk_view_scroll_set(window->view, box.top, screen->left);
    }
    screen->is_moved = false;
    BK_ASSERT(screen->top < screen->lines);
}

/// The row of the text where a line starts. One that is folded is where the line before it ends.
/// The number is a guess while the lines before it are not measured, and looking at any line may
/// measure it. So nobody keeps it: it only says something next to another one that was just asked.
/// False if it is not known, and then the row is zero.
static bool screen_rows_starts(const bk_vim_screen *screen, uint32_t line, uint32_t *row) {
    blk_view_box box;
    BK_ASSERT(line < screen->lines);
    BK_ASSERT(screen->rows > 0);
    const uint32_t place = bk_vim_line_start(screen->window, line);
    const bool is_known = screen_rows_box(screen->window, line, place, &box);
    *row = is_known ? box.row : 0U;
    return is_known;
}

/// The row where a line ends. To find the box of its end the view counts all of its letters, so
/// where nothing wraps it is the row where it starts.
static bool screen_rows_ends(const bk_vim_screen *screen, uint32_t line, uint32_t *row) {
    blk_view_box box;
    BK_ASSERT(line < screen->lines);
    BK_ASSERT(screen->rows > 0);
    if (!screen->wraps) return screen_rows_starts(screen, line, row);
    const uint32_t place = bk_vim_line_end(screen->window, line);
    const bool is_known = screen_rows_box(screen->window, line, place, &box);
    *row = is_known ? box.row : 0U;
    return is_known;
}

static uint32_t screen_rows_first(const bk_vim_screen *screen, uint32_t line) {
    uint32_t row = 0;
    const bool is_known = screen_rows_starts(screen, line, &row);
    BK_ASSERT(is_known || row == 0);
    return row;
}

static uint32_t screen_rows_last(const bk_vim_screen *screen, uint32_t line) {
    uint32_t row = 0;
    const bool is_known = screen_rows_ends(screen, line, &row);
    BK_ASSERT(is_known || row == 0);
    return row;
}

/// The one before goes first: if it is measured now, the row of this one is another. A line is not
/// hidden because a width is missing.
static bool screen_rows_is_folded(const bk_vim_screen *screen, uint32_t line) {
    BK_ASSERT(line < screen->lines);
    BK_ASSERT(screen->window->view != NULL);
    if (line <= screen->first) return line < screen->first;
    uint32_t before = 0;
    uint32_t row = 0;
    if (!screen_rows_ends(screen, line - 1U, &before)) return false;
    return screen_rows_starts(screen, line, &row) && row == before;
}

uint32_t bk_vim_screen_rows_all(const bk_vim_screen *screen, uint32_t line) {
    BK_ASSERT(line < screen->lines);
    BK_ASSERT(screen->rows > 0);
    if (screen_rows_is_folded(screen, line)) return 0;
    if (!screen->wraps) return 1U;
    uint32_t last = 0;
    uint32_t first = 0;
    if (!screen_rows_ends(screen, line, &last)) return 1U;
    if (!screen_rows_starts(screen, line, &first)) return 1U;
    return last > first ? last - first + 1U : 1U;
}

/// The rows of a line that was found as one that is seen. Another answer may say that it is hidden
/// only where a width is missing.
static uint32_t screen_rows_seen(const bk_vim_screen *screen, uint32_t line) {
    const uint32_t rows = bk_vim_screen_rows_all(screen, line);
    BK_ASSERT(line < screen->lines);
    BK_ASSERT(rows > 0 || blk_view_widths_missing(screen->window->view, NULL, 0) > 0);
    return rows > 0 ? rows : 1U;
}

/// Between two lines, all that is folded has the row where the first one ends, and the other has
/// one after it. That is so with any guess of the rows of the ones in between.
uint32_t bk_vim_screen_next(const bk_vim_screen *screen, uint32_t line) {
    const uint32_t next = line + 1U;
    BK_ASSERT(line < screen->lines);
    if (line < screen->first) return screen->first;
    if (next >= screen->lines || !screen_rows_is_folded(screen, next)) return next;
    uint32_t low = next + 1U;
    uint32_t high = screen->lines;
    while (low < high) {
        const uint32_t middle = low + ((high - low) / 2U);
        uint32_t row = 0;
        const bool is_known = screen_rows_starts(screen, middle, &row);
        if (!is_known || row > screen_rows_last(screen, line)) {
            high = middle;
        } else {
            low = middle + 1U;
        }
    }
    BK_ASSERT(low > line);
    return low;
}

/// The line itself, or the one before what is folded with it.
static uint32_t screen_rows_head(const bk_vim_screen *screen, uint32_t line) {
    BK_ASSERT(line < screen->lines);
    BK_ASSERT(screen->first < screen->lines);
    if (line <= screen->first) return screen->first;
    if (!screen_rows_is_folded(screen, line)) return line;
    uint32_t low = screen->first;
    uint32_t high = line - 1U;
    while (low < high) {
        const uint32_t middle = low + ((high - low) / 2U);
        const uint32_t row = screen_rows_last(screen, middle);
        if (row >= screen_rows_last(screen, line)) {
            high = middle;
        } else {
            low = middle + 1U;
        }
    }
    return low;
}

uint32_t bk_vim_screen_before(const bk_vim_screen *screen, uint32_t line) {
    BK_ASSERT(line <= screen->lines);
    BK_ASSERT(screen->lines > 0);
    return line == 0 ? screen->first : screen_rows_head(screen, line - 1U);
}

/// The row of a place that is far away, with all the lines measured, which costs much less than to
/// ask for each one. False if the text ends before.
static bool screen_rows_jump(
    const bk_vim_screen *screen, bk_vim_screen_spot *spot, uint32_t count, bool is_down) {
    const uint32_t last = bk_vim_screen_before(screen, screen->lines);
    for (uint32_t turn = 0; turn < screen->lines; turn += 1) {
        if (blk_view_step(screen->window->view) == 1U) break;
    }
    const uint32_t row = screen_rows_first(screen, spot->line) + spot->part;
    const uint32_t end = screen_rows_last(screen, last);
    BK_ASSERT(last >= screen->first);
    const uint32_t most = is_down ? (end > row ? end - row : 0U) : row;
    const uint32_t moved = count < most ? count : most;
    const uint32_t wanted = is_down ? row + moved : row - moved;
    uint32_t low = screen->first;
    uint32_t high = last;
    while (low < high) { // The first line that ends in that row or after it.
        const uint32_t middle = low + ((high - low) / 2U);
        if (screen_rows_last(screen, middle) >= wanted) {
            high = middle;
        } else {
            low = middle + 1U;
        }
    }
    const uint32_t first = screen_rows_first(screen, low);
    const uint32_t rows = screen_rows_seen(screen, low);
    const uint32_t part = wanted > first ? wanted - first : 0U;
    *spot = (bk_vim_screen_spot){.line = low, .part = part < rows ? part : rows - 1U};
    return count <= most;
}

bool bk_vim_screen_walk(
    const bk_vim_screen *screen, bk_vim_screen_spot *spot, uint32_t count, bool is_down) {
    uint32_t left = count;
    BK_ASSERT(spot->line < screen->lines);
    if (screen_rows_is_folded(screen, spot->line)) {
        const bool is_before = spot->line < screen->first;
        spot->line = screen_rows_head(screen, spot->line);
        spot->part = is_before ? 0U : screen_rows_seen(screen, spot->line) - 1U;
    }
    if (count > SCREEN_ROWS_NEAR) return screen_rows_jump(screen, spot, count, is_down);
    while (is_down) {
        const uint32_t rows = screen_rows_seen(screen, spot->line);
        if (spot->part >= rows) spot->part = rows - 1U; // It was a guess: `bk_vim_screen_still`.
        const uint32_t under = rows - 1U - spot->part;
        const uint32_t next = left > under ? bk_vim_screen_next(screen, spot->line) : spot->line;
        const bool is_last = next == spot->line || next >= screen->lines;
        if (is_last) spot->part += left < under ? left : under;
        if (is_last) return left <= under;
        left -= under + 1U;
        *spot = (bk_vim_screen_spot){.line = next};
    }
    while (left > spot->part) {
        const bool is_first = spot->line <= screen->first;
        left -= spot->part + (is_first ? 0U : 1U);
        spot->part = 0;
        if (is_first) return false;
        spot->line = bk_vim_screen_before(screen, spot->line);
        spot->part = screen_rows_seen(screen, spot->line) - 1U;
    }
    spot->part -= left;
    return true;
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
        // The lines after the first one are not hidden, as `bk_vim_screen_next` found them.
        const bool is_one = !screen->wraps && line > screen->top;
        const uint32_t rows = is_one ? 1U : bk_vim_screen_rows_all(screen, line);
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
    // Looking for the place may measure what is before it, and move where the screen starts.
    blk_view_box box;
    const uint32_t line = bk_vim_place_of(screen->window, place).row;
    if (!screen_rows_box(screen->window, line, place, &box)) return true;
    if (blk_view_info_get(screen->window->view, &info) != BLK_OK) return true;
    const uint64_t seen = (uint64_t)screen->rows * box.height;
    return box.top >= info.scroll_top && box.top + box.height <= info.scroll_top + seen;
}

uint32_t bk_vim_screen_part(const bk_vim_screen *screen, bk_vim_place place) {
    blk_view_box box;
    uint32_t first = 0;
    BK_ASSERT(place.row < screen->lines);
    if (!screen_rows_starts(screen, place.row, &first)) return 0;
    const uint32_t at = bk_vim_byte_of(screen->window, place);
    if (!screen_rows_box(screen->window, place.row, at, &box)) return 0;
    BK_ASSERT(box.row >= first);
    return box.row - first;
}

bool bk_vim_screen_still(
    const bk_vim_screen *screen, bk_vim_place place, uint32_t part, uint32_t *turns) {
    BK_ASSERT(place.row < screen->lines);
    BK_ASSERT(*turns < SCREEN_ROWS_TURNS);
    *turns += 1;
    return *turns == SCREEN_ROWS_TURNS || bk_vim_screen_part(screen, place) == part;
}

/// The first byte of a line that is in one of its rows or after it, or the end of the line.
static uint32_t screen_rows_byte(const bk_vim_screen *screen, uint32_t line, uint32_t part) {
    bk_vim_near text = bk_vim_near_open(screen->window, line);
    const uint32_t start = text.start;
    const uint32_t wanted = screen_rows_first(screen, line) + part;
    uint32_t low = 0;
    uint32_t high = text.size;
    if (part == 0) return 0;
    while (low < high) {
        uint32_t middle = bk_vim_near_start(&text, low + ((high - low) / 2U));
        if (middle < low) middle = low;
        BK_ASSERT(middle < high);
        blk_view_box box;
        const bool is_known = screen_rows_box(screen->window, line, start + middle, &box);
        if (is_known && box.row >= wanted) {
            high = middle;
        } else {
            low = middle + 1U;
            while (low < high && (bk_vim_near_byte(&text, low) & 0xC0U) == 0x80U) low += 1;
        }
    }
    BK_ASSERT(high <= text.size);
    return high;
}

bk_vim_screen_letters bk_vim_screen_letters_of(
    const bk_vim_screen *screen, uint32_t line, uint32_t part) {
    const uint32_t rows = bk_vim_screen_rows_all(screen, line);
    BK_ASSERT(line < screen->lines);
    BK_ASSERT(screen->rows > 0);
    const bool is_last = part + 1U >= rows; // A line that is hidden has none.
    const uint32_t start = screen_rows_byte(screen, line, part);
    const uint32_t end = is_last ? bk_vim_line_size(screen->window, line)
                                 : screen_rows_byte(screen, line, part + 1U);
    // The rows may be others for the second one. Then all of it is done again.
    return (bk_vim_screen_letters){
        .start = start, .end = end > start ? end : start, .is_last = is_last};
}

uint32_t bk_vim_screen_column(
    const bk_vim_screen *screen, uint32_t line, uint32_t part, uint32_t column) {
    const bk_vim_window *window = screen->window;
    const bk_vim_screen_letters letters = bk_vim_screen_letters_of(screen, line, part);
    bk_vim_near text = bk_vim_near_open(window, line);
    const uint32_t tab_size = bk_vim_tab_size(window);
    const uint32_t before = bk_vim_near_columns(&text, letters.start, tab_size);
    uint32_t at = letters.start;
    uint32_t columns = 0;
    BK_ASSERT(letters.start <= letters.end);
    while (at < letters.end) {
        const uint32_t next = bk_vim_near_after(&text, at);
        columns += bk_vim_near_width(&text, at, before + columns, tab_size);
        if (column < columns) return at;
        at = next;
    }
    const bool past_end = letters.is_last &&
                          (window->insert.one_command != 0 ||
                              bk_vim_row_column(window, line, BK_VIM_COLUMN_MAX) == text.size);
    BK_ASSERT(at <= text.size);
    if (past_end || at == letters.start) return at;
    return bk_vim_near_before(&text, at);
}

uint32_t bk_vim_screen_column_by(const bk_vim_screen *screen, bk_vim_place place, uint32_t column) {
    uint32_t found = 0;
    uint32_t turns = 0;
    bool is_still = false;
    BK_ASSERT(place.row < screen->lines);
    while (!is_still) {
        const uint32_t part = bk_vim_screen_part(screen, place);
        found = bk_vim_screen_column(screen, place.row, part, column);
        is_still = bk_vim_screen_still(screen, place, part, &turns);
    }
    BK_ASSERT(found <= bk_vim_line_size(screen->window, place.row));
    return found;
}

/// Where a motion by rows is, and the column of the row that it wants.
typedef struct screen_rows_walk {
    bk_vim_screen_spot spot;
    uint32_t column;
} screen_rows_walk;

static screen_rows_walk screen_rows_start(const bk_vim_screen *screen, uint32_t want) {
    const bk_vim_window *window = screen->window;
    const bk_vim_place at = bk_vim_place_of(window, window->cursor);
    screen_rows_walk walk = {.spot = {.line = at.row, .part = bk_vim_screen_part(screen, at)}};
    BK_ASSERT(screen->columns > 0);
    if (want == BK_VIM_COLUMN_MAX) {
        walk.column = screen->columns - 1U;
        return walk;
    }
    const uint32_t column = bk_vim_columns_at(window, at);
    const uint32_t start = bk_vim_screen_letters_of(screen, at.row, walk.spot.part).start;
    if (start > at.column) return walk; // The rows are others now, and it is done again.
    // A column that another motion by rows left counts the rows before as whole ones.
    walk.column = want == column ? column - bk_vim_columns_at(window, (bk_vim_place){at.row, start})
                                 : want % screen->columns;
    const uint64_t end = (uint64_t)(walk.spot.part + 1U) * screen->columns;
    // It is after the end of the line. The one of the cursor never is, with any guess of its rows.
    if (want != column && want >= end) walk.column = screen->columns - 1U;
    return walk;
}

bool bk_vim_screen_go(bk_vim_window *window, uint32_t count, bool is_down) {
    bk_vim_screen screen = {0};
    if (!bk_vim_screen_get(window, &screen)) return false;
    const uint32_t want = bk_vim_want(window);
    const bk_vim_place from = bk_vim_place_of(window, window->cursor);
    screen_rows_walk walk = {0};
    uint32_t column = 0;
    uint32_t turns = 0;
    bool is_done = false;
    bool is_still = false;
    while (!is_still) {
        walk = screen_rows_start(&screen, want);
        const uint32_t part = walk.spot.part;
        is_done = bk_vim_screen_walk(&screen, &walk.spot, count, is_down);
        BK_ASSERT(walk.spot.line < screen.lines);
        column = bk_vim_screen_column(&screen, walk.spot.line, walk.spot.part, walk.column);
        is_still = bk_vim_screen_still(&screen, from, part, &turns);
    }
    window->cursor = bk_vim_line_start(window, walk.spot.line) + column;
    window->want = want == BK_VIM_COLUMN_MAX ? want
                                             : (walk.spot.part * screen.columns) + walk.column;
    window->wants_again = false;
    BK_ASSERT(window->cursor <= bk_vim_size(window));
    return is_done;
}

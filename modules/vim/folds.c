#define BLK_UNSTABLE
#include "vim/folds.h"

#include "base/assert.h"

#include "blinky.h"
#include "vim/lines.h"
#include "vim/operators.h"
#include "vim/screen_rows.h"
#include "vim/structs.h"

#include <stdbool.h>
#include <stddef.h>
#include <stdint.h>

static bool folds_row(const bk_vim_window *window, uint32_t place, uint32_t *row) {
    blk_view_box box = {.size = sizeof(box)};
    BK_ASSERT(window->view != NULL);
    BK_ASSERT(place <= bk_vim_size(window));
    if (blk_view_box_get(window->view, place, 0, &box) != BLK_OK) return false;
    *row = box.row;
    return true;
}

/// Who deletes a fold deletes what is not seen, so this has to be sure. Where the width of a letter
/// lacks, the screen says that everything is in the same row.
static bool folds_are_one(const bk_vim_window *window, uint32_t first, uint32_t last) {
    uint32_t end = 0;
    uint32_t start = 0;
    BK_ASSERT(first <= last);
    BK_ASSERT(last <= bk_vim_row_last(window));
    if (first == last) return true;
    if (!folds_row(window, bk_vim_line_end(window, first), &end)) return false;
    if (!folds_row(window, bk_vim_line_start(window, last), &start)) return false;
    // To look at the second one may have measured lines before both.
    return folds_row(window, bk_vim_line_end(window, first), &end) && end == start;
}

/// The line that is seen before what has another one, or itself.
static uint32_t folds_first(const bk_vim_screen *screen, uint32_t row) {
    BK_ASSERT(row < screen->lines);
    if (row <= screen->first) return row; // Nothing is seen before the first one.
    const uint32_t first = bk_vim_screen_before(screen, row + 1U);
    BK_ASSERT(first <= row);
    return folds_are_one(screen->window, first, row) ? first : row;
}

/// The last line of what goes after one that is seen, or itself.
static uint32_t folds_last(const bk_vim_screen *screen, uint32_t first) {
    BK_ASSERT(first < screen->lines);
    if (first < screen->first) return first;
    const uint32_t next = bk_vim_screen_next(screen, first);
    BK_ASSERT(next > first);
    return folds_are_one(screen->window, first, next - 1U) ? next - 1U : first;
}

static bk_vim_fold folds_at(const bk_vim_screen *screen, uint32_t row) {
    const uint32_t first = folds_first(screen, row);
    const uint32_t last = folds_last(screen, first);
    BK_ASSERT(first <= row);
    BK_ASSERT(first <= last);
    // It was not known the second time.
    if (last < row) return (bk_vim_fold){.first = row, .last = row};
    return (bk_vim_fold){.first = first, .last = last};
}

bk_vim_fold bk_vim_fold_of(const bk_vim_window *window, uint32_t row) {
    bk_vim_screen screen = {0};
    BK_ASSERT(window->buffer != NULL);
    BK_ASSERT(row <= bk_vim_row_last(window));
    if (!bk_vim_screen_get(window, &screen)) return (bk_vim_fold){.first = row, .last = row};
    return folds_at(&screen, row);
}

bool bk_vim_fold_ends(const bk_vim_window *window, uint32_t row) {
    BK_ASSERT(window->buffer != NULL);
    BK_ASSERT(row <= bk_vim_row_last(window));
    if (row == bk_vim_row_last(window)) return false;
    const bk_vim_fold fold = bk_vim_fold_of(window, row);
    return fold.first < fold.last && fold.last == row;
}

bool bk_vim_fold_down(const bk_vim_window *window, uint32_t count, uint32_t *row) {
    const uint32_t last = bk_vim_row_last(window);
    bk_vim_screen screen = {0};
    BK_ASSERT(count > 0);
    BK_ASSERT(*row <= last);
    if (!bk_vim_screen_get(window, &screen)) {
        if (*row == last) return false;
        *row = count < last - *row ? *row + count : last;
        return true;
    }
    uint32_t at = folds_at(&screen, *row).last;
    if (at == last) return false;
    // With so many, there is no need to count what is folded before.
    if (count >= last - at) at = last;
    for (uint32_t left = count; left > 0 && at < last; left -= 1) {
        at = at < screen.first ? screen.first : at + 1U;
        if (left > 1) at = folds_last(&screen, at);
    }
    *row = folds_first(&screen, at);
    BK_ASSERT(*row <= last);
    return true;
}

bool bk_vim_fold_up(const bk_vim_window *window, uint32_t count, uint32_t *row) {
    bk_vim_screen screen = {0};
    BK_ASSERT(count > 0);
    BK_ASSERT(*row <= bk_vim_row_last(window));
    if (!bk_vim_screen_get(window, &screen)) {
        if (*row == 0) return false;
        *row = count < *row ? *row - count : 0U;
        return true;
    }
    uint32_t at = folds_first(&screen, *row);
    if (at <= screen.first) return false;
    if (count >= at - screen.first) at = screen.first;
    for (uint32_t left = count; left > 0 && at > screen.first; left -= 1) {
        at = folds_first(&screen, at - 1U);
    }
    *row = at;
    return true;
}

bool bk_vim_fold_lines(const bk_vim_window *window, uint32_t count, bk_vim_fold *lines) {
    const uint32_t row = bk_vim_place_of(window, window->cursor).row;
    BK_ASSERT(count > 0);
    *lines = bk_vim_fold_of(window, row);
    if (count == 1) return true;
    uint32_t last = row;
    const bool is_done = bk_vim_fold_down(window, count - 1U, &last);
    if (is_done) lines->last = bk_vim_fold_of(window, last).last;
    BK_ASSERT(lines->first <= lines->last);
    return is_done;
}

void bk_vim_fold_select(bk_vim_window *window) {
    const bk_vim_place anchor = bk_vim_place_of(window, window->anchor);
    const bk_vim_place cursor = bk_vim_place_of(window, window->cursor);
    const bool is_down = anchor.row <= cursor.row;
    BK_ASSERT(window->mode == BK_VIM_VISUAL_LINE);
    if (window->view == NULL) return;
    const uint32_t first = is_down ? anchor.row : cursor.row;
    const uint32_t last = is_down ? cursor.row : anchor.row;
    const uint32_t start = bk_vim_fold_of(window, first).first;
    const uint32_t end = bk_vim_fold_of(window, last).last;
    if (start == first && end == last) return;
    (void)bk_vim_want(window); // `j` goes on in the column of the cursor of before.
    uint32_t *top = is_down ? &window->anchor : &window->cursor;
    uint32_t *bottom = is_down ? &window->cursor : &window->anchor;
    if (start != first) *top = bk_vim_line_start(window, start);
    if (end != last) *bottom = bk_vim_line_end(window, end);
    BK_ASSERT(window->cursor <= bk_vim_size(window));
}

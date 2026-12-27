#define BLK_UNSTABLE
#include "vim/find_lines.h"

#include "base/assert.h"

#include "blinky.h"
#include "vim/lines.h"
#include "vim/motions.h"
#include "vim/near.h"
#include "vim/screen.h"
#include "vim/screen_rows.h"
#include "vim/structs.h"

#include <stdbool.h>
#include <stdint.h>

/// The lines where a letter is looked for, from `first` up to `end`.
typedef struct find_lines {
    const bk_vim_window *window;
    const bk_vim_find *find;
    bk_vim_screen screen;
    uint32_t first;
    uint32_t end;
} find_lines;

/// The last letter of a line, or its start if it has none.
static bk_vim_place find_lines_last(const bk_vim_window *window, uint32_t row) {
    bk_vim_near line = bk_vim_near_open(window, row);
    BK_ASSERT(row <= bk_vim_row_last(window));
    const uint32_t column = line.size == 0 ? 0U : bk_vim_near_before(&line, line.size);
    BK_ASSERT(column <= line.size);
    return (bk_vim_place){.row = row, .column = column};
}

/// The place beside a letter that was found, on the side of the cursor.
static bk_vim_place find_lines_till(const find_lines *self, bk_vim_near *line, bk_vim_place at) {
    BK_ASSERT(at.column < line->size);
    BK_ASSERT(at.row >= self->first);
    if (self->find->is_forward) {
        if (at.column == 0) {
            const uint32_t row = bk_vim_screen_before(&self->screen, at.row);
            return row < at.row ? find_lines_last(self->window, row) : at;
        }
        at.column = bk_vim_near_before(line, at.column);
        return at;
    }
    const uint32_t after = bk_vim_near_after(line, at.column);
    const uint32_t row = bk_vim_screen_next(&self->screen, at.row);
    if (after < line->size || row >= self->screen.lines) {
        return (bk_vim_place){.row = at.row, .column = after};
    }
    return (bk_vim_place){.row = row, .column = 0};
}

static bool find_lines_is_past(bk_vim_place place, bk_vim_place start, bool is_forward) {
    const bk_vim_place first = is_forward ? start : place;
    const bk_vim_place second = is_forward ? place : start;
    BK_ASSERT(first.row != UINT32_MAX);
    BK_ASSERT(second.row != UINT32_MAX);
    if (first.row != second.row) return first.row < second.row;
    return first.column < second.column;
}

/// Looks in a line, from a column on. True if it was there the last time that was left, and then
/// `place` goes to it.
static bool find_lines_row(
    const find_lines *self, bk_vim_place from, uint32_t *left, bk_vim_place *place) {
    const bk_vim_find *find = self->find;
    bk_vim_near line = bk_vim_near_open(self->window, from.row);
    uint32_t at = from.column;
    BK_ASSERT(*left > 0);
    BK_ASSERT(at <= line.size);
    while (find->is_forward ? at < line.size : at > 0) {
        if (!find->is_forward) at = bk_vim_near_before(&line, at);
        const bool is_there = bk_vim_near_letter(&line, at) == find->letter;
        const bk_vim_place found = {.row = from.row, .column = at};
        if (find->is_forward) at = bk_vim_near_after(&line, at);
        if (!is_there) continue;
        if (*left > 1) {
            *left -= 1;
            continue;
        }
        const bk_vim_place end = find->is_till ? find_lines_till(self, &line, found) : found;
        const bool has_moved = find_lines_is_past(end, *place, find->is_forward);
        // `;` after a `t` goes to the next one, or it would stay before the same letter for ever.
        if (!has_moved && find->is_again && find->count == 1) continue;
        if (has_moved) *place = end;
        return true;
    }
    return false;
}

bool bk_vim_find_letter_lines(bk_vim_window *window, bk_vim_place *place, const bk_vim_find *find) {
    if (window->is_screen_late) bk_vim_screen_follow(window);
    BK_ASSERT(find->count > 0);
    BK_ASSERT(place->row <= bk_vim_row_last(window));
    find_lines self = {.window = window, .find = find};
    if (!bk_vim_screen_get(window, &self.screen)) return bk_vim_find_letter(window, place, find);
    self.first = self.screen.top < place->row ? self.screen.top : place->row;
    self.end = bk_vim_screen_bottom(&self.screen).line;
    if (self.end <= place->row) self.end = place->row + 1U;
    uint32_t left = find->count;
    bk_vim_place from = *place;
    if (find->is_forward) {
        bk_vim_near line = bk_vim_near_open(window, from.row);
        if (from.column < line.size) from.column = bk_vim_near_after(&line, from.column);
    }
    while (!find_lines_row(&self, from, &left, place)) {
        const uint32_t row = find->is_forward ? bk_vim_screen_next(&self.screen, from.row)
                                              : bk_vim_screen_before(&self.screen, from.row);
        if (find->is_forward ? row >= self.end : row >= from.row || row < self.first) return false;
        from.row = row;
        from.column = find->is_forward ? 0U : bk_vim_line_size(window, row);
    }
    BK_ASSERT(place->row >= self.first);
    BK_ASSERT(place->row < self.end || find->is_till);
    return true;
}

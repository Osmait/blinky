// Where the next match is, and the one before: `searchit` of Vim, with its rules line by line.
#define BLK_UNSTABLE
#include "vim/search.h"

#include "base/assert.h"

#include "vim/lines.h"
#include "vim/matches.h"
#include "vim/scratch.h"
#include "vim/structs.h"

#include <stdbool.h>
#include <stddef.h>
#include <stdint.h>

/// A row, or none: before the first one, or after the last.
typedef int64_t seek_row;

/// The first match that starts in a row, from a column on.
static bool seek_in_row(bk_vim_window *window, uint32_t row, uint32_t column, bk_vim_match *match) {
    const uint32_t from = bk_vim_line_start(window, row) + column;
    BK_ASSERT(from <= bk_vim_line_end(window, row));
    BK_ASSERT(row <= bk_vim_row_last(window));
    return bk_vim_match_next(window, from, match) && match->start <= bk_vim_line_end(window, row);
}

/// The next match of the same row, after another one. As with the `c` of `'cpoptions'`, it starts
/// where that one ends.
static bool seek_in_row_after(bk_vim_window *window, uint32_t row, bk_vim_match *match) {
    const uint32_t start = bk_vim_line_start(window, row);
    const uint32_t end = bk_vim_line_end(window, row);
    BK_ASSERT(match->start <= match->end);
    BK_ASSERT(match->start >= start);
    if (match->end >= end) return false;
    const uint32_t from = match->end == match->start ? bk_vim_match_step(window, match->end)
                                                     : match->end;
    return from < end && seek_in_row(window, row, from - start, match);
}

/// How many columns the letter of a place takes. At the end of a line, one.
static uint32_t seek_letter(const bk_vim_window *window, bk_vim_place at) {
    const bk_vim_text line = bk_vim_line(window, at.row);
    BK_ASSERT(at.column <= line.size);
    const uint32_t size = at.column >= line.size ? 1U
                                                 : bk_vim_step_after(line, at.column) - at.column;
    BK_ASSERT(size > 0);
    return size;
}

/// Whether a match of the first row is after the place where it starts.
static bool seek_is_after(const bk_vim_window *window, const bk_vim_seek *seek, uint32_t limit,
    const bk_vim_match *match) {
    const uint32_t row = seek->from.row;
    const uint32_t start = bk_vim_line_start(window, row);
    const uint32_t end = bk_vim_line_end(window, row);
    BK_ASSERT(match->start >= start);
    BK_ASSERT(match->start <= end);
    if (seek->by_end) return match->end > end || match->end > start + limit;
    // One at the end of the line counts as if it was in the letter before.
    const uint32_t at_end = match->start == end ? 1U : 0U;
    return match->start >= start + limit + at_end;
}

typedef enum seek_done {
    SEEK_FOUND,
    SEEK_NEXT, // There is none here.
    SEEK_NONE, // Nor anywhere else.
} seek_done;

/// Looks from a row on. In the first one, only after the place.
static seek_done seek_down(
    bk_vim_window *window, const bk_vim_seek *seek, bool is_round, bk_vim_match *match) {
    const uint32_t limit = seek->from.column +
                           (seek->takes_start ? 0U : seek_letter(window, seek->from));
    uint32_t row = is_round ? 0U : seek->from.row;
    BK_ASSERT(row <= bk_vim_row_last(window));
    if (!bk_vim_match_next(window, bk_vim_line_start(window, row), match)) return SEEK_NEXT;
    const uint32_t found = bk_vim_place_of(window, match->start).row;
    BK_ASSERT(found >= row);
    if (is_round) return found <= seek->from.row ? SEEK_FOUND : SEEK_NONE;
    if (found != row) return SEEK_FOUND;
    while (!seek_is_after(window, seek, limit, match)) {
        if (seek_in_row_after(window, row, match)) continue;
        if (row == bk_vim_row_last(window)) return SEEK_NEXT;
        row += 1;
        const bool is_there = bk_vim_match_next(window, bk_vim_line_start(window, row), match);
        return is_there ? SEEK_FOUND : SEEK_NEXT;
    }
    return SEEK_FOUND;
}

/// The last row with a match, up to a row. The engine only looks forward, so it goes back by twice
/// as many rows each time.
static seek_row seek_row_before(bk_vim_window *window, uint32_t last) {
    uint32_t end = last + 1U; // The rows from here on are done.
    uint32_t step = 1;
    BK_ASSERT(last <= bk_vim_row_last(window));
    while (end > 0) {
        const uint32_t first = end > step ? end - step : 0U;
        seek_row found = -1;
        uint32_t row = first;
        bk_vim_match match = {0};
        while (row < end && bk_vim_match_next(window, bk_vim_line_start(window, row), &match)) {
            const uint32_t at = bk_vim_place_of(window, match.start).row;
            BK_ASSERT(at >= row);
            if (at >= end) break;
            found = at;
            row = at + 1U;
        }
        if (found >= 0) return found;
        end = first;
        step *= 2U;
    }
    return -1;
}

/// Whether a match is before the place where it starts.
static bool seek_is_before(const bk_vim_window *window, const bk_vim_seek *seek, uint32_t limit,
    const bk_vim_match *match) {
    const uint32_t start = bk_vim_line_start(window, seek->from.row);
    BK_ASSERT(match->start <= match->end);
    BK_ASSERT(limit >= seek->from.column);
    if (seek->by_end) return match->end <= start + limit;
    return match->start < start + limit;
}

/// The last match of a row that counts. False if there is none.
static bool seek_last(bk_vim_window *window, const bk_vim_seek *seek, uint32_t row, bool is_round,
    bk_vim_match *match) {
    const uint32_t limit = seek->from.column +
                           (seek->takes_start ? seek_letter(window, seek->from) : 0U);
    bk_vim_match next = {0};
    bool has_one = false;
    bool is_there = seek_in_row(window, row, 0, &next);
    BK_ASSERT(row <= bk_vim_row_last(window));
    while (is_there && (is_round || seek_is_before(window, seek, limit, &next))) {
        *match = next;
        has_one = true;
        is_there = seek_in_row_after(window, row, &next);
    }
    BK_ASSERT(!has_one || match->start <= match->end);
    return has_one;
}

static seek_done seek_up(
    bk_vim_window *window, const bk_vim_seek *seek, bool is_round, bk_vim_match *match) {
    seek_row row = is_round ? (seek_row)bk_vim_row_last(window) : (seek_row)seek->from.row;
    if (!is_round && seek->from.column == 0 && !seek->takes_start) row -= 1;
    BK_ASSERT(row >= -1);
    while (row >= 0) {
        row = seek_row_before(window, (uint32_t)row);
        if (row < 0) return SEEK_NEXT;
        if (is_round && row < (seek_row)seek->from.row) return SEEK_NONE;
        if (seek_last(window, seek, (uint32_t)row, is_round, match)) return SEEK_FOUND;
        if (is_round && row <= (seek_row)seek->from.row) return SEEK_NONE;
        row -= 1;
    }
    BK_ASSERT(row < 0);
    return SEEK_NEXT;
}

bool bk_vim_seek_find(
    bk_vim_window *window, const bk_vim_seek *seek, bk_vim_match *match, bool *has_wrapped) {
    BK_ASSERT(seek->from.row <= bk_vim_row_last(window));
    BK_ASSERT(has_wrapped != NULL);
    for (uint32_t round = 0; round < 2; round += 1) {
        const bool is_round = round == 1;
        const seek_done done = seek->is_forward ? seek_down(window, seek, is_round, match)
                                                : seek_up(window, seek, is_round, match);
        if (done == SEEK_FOUND && is_round) *has_wrapped = true;
        if (done == SEEK_FOUND) return true;
        if (done == SEEK_NONE || !seek->wraps) return false;
    }
    return false;
}

uint32_t bk_vim_seek_left(uint32_t count, uint32_t left, uint32_t place, uint32_t *first) {
    BK_ASSERT(left > 0);
    BK_ASSERT(left <= count);
    if (left == count) {
        *first = place;
        return left;
    }
    if (place != *first) return left;
    *first = BK_VIM_NOWHERE; // Only once.
    return ((left - 1U) % (count - left)) + 1U;
}

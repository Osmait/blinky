#define BLK_UNSTABLE
#include "vim/screen_scroll.h"

#include "base/assert.h"

#include "vim/screen_rows.h"
#include "vim/structs.h"

#include <stdbool.h>
#include <stddef.h>
#include <stdint.h>

static uint32_t screen_scroll_off(const bk_vim_screen *screen) {
    BK_ASSERT(screen->rows > 0);
    BK_ASSERT(screen->window != NULL);
    return screen->window->options.scroll_off;
}

void bk_vim_screen_middle_at(
    bk_vim_screen *screen, uint32_t line, bool is_put, bool is_above_first) {
    uint32_t above = line; // The lines that are seen around it.
    uint32_t below = line;
    uint32_t used = bk_vim_screen_rows(screen, line);
    uint32_t top = line;
    bool is_full = false;
    BK_ASSERT(line < screen->lines);
    for (uint32_t turn = is_above_first ? 1U : 0U; top > screen->first && !is_full; turn += 1) {
        if (turn % 2U == 0) {
            const uint32_t next = below < screen->lines ? bk_vim_screen_next(screen, below) : below;
            if (next < screen->lines) {
                below = next;
                used += bk_vim_screen_rows(screen, below);
                is_full = used > screen->rows;
            } else if (is_put) {
                used += 1;
            }
            continue;
        }
        above = bk_vim_screen_before(screen, above);
        used += bk_vim_screen_rows(screen, above);
        is_full = used > screen->rows;
        if (!is_full) top = above;
    }
    BK_ASSERT(top <= line);
    screen->top = top;
}

void bk_vim_screen_top_at(bk_vim_screen *screen, uint32_t line, bool is_put) {
    const uint32_t off = screen_scroll_off(screen);
    const uint32_t least = is_put ? 0U : 1U;
    uint32_t used = bk_vim_screen_rows(screen, line);
    uint32_t scrolled = line < screen->top ? used : 0U;
    uint32_t below = bk_vim_screen_next(screen, line);
    uint32_t top = line;
    uint32_t around = 0;
    BK_ASSERT(line < screen->lines);
    while (top > screen->first) {
        const uint32_t before = bk_vim_screen_before(screen, top);
        const uint32_t rows = bk_vim_screen_rows(screen, before);
        if (before < screen->top) scrolled += rows;
        if ((top >= screen->top || scrolled > least) && around >= off) break;
        used += rows;
        if (around + rows <= off && below < screen->lines) {
            used += bk_vim_screen_rows_all(screen, below);
            below = bk_vim_screen_next(screen, below);
        }
        if (used > screen->rows) break;
        around += rows;
        top = before;
        // The model of Vim goes down two lines for each one up.
        if (below < screen->lines) below = bk_vim_screen_next(screen, below);
    }
    if (used > screen->rows) {
        bk_vim_screen_middle_at(screen, line, false, false);
    } else if (top < screen->top || is_put) {
        screen->top = top;
    }
    if (screen->top > line) screen->top = line;
    BK_ASSERT(screen->top < screen->lines);
}

/// The lines around the cursor, as they are counted from it, and how many rows have to scroll.
typedef struct screen_scroll_around {
    bk_vim_screen_end end;
    uint32_t used;
    int64_t scrolled;
} screen_scroll_around;

/// Fills the window from a line up.
static bk_vim_screen_end screen_scroll_fill(bk_vim_screen *screen, uint32_t line) {
    uint32_t used = bk_vim_screen_rows(screen, line);
    uint32_t top = line;
    BK_ASSERT(line < screen->lines);
    while (top > screen->first) {
        const uint32_t before = bk_vim_screen_before(screen, top);
        const uint32_t rows = bk_vim_screen_rows(screen, before);
        if (used + rows > screen->rows) break;
        used += rows;
        top = before;
    }
    screen->top = top;
    BK_ASSERT(used <= screen->rows);
    return (bk_vim_screen_end){
        .line = bk_vim_screen_next(screen, line), .empty = screen->rows - used};
}

/// Adds the lines above and below it while `'scrolloff'` asks for them, or until it is full.
static void screen_scroll_gather(
    const bk_vim_screen *screen, uint32_t line, uint32_t least, screen_scroll_around *around) {
    const uint32_t off = screen_scroll_off(screen);
    const uint32_t end = around->end.line;
    uint32_t above = line;
    uint32_t below = line;
    uint32_t extra = 0;
    BK_ASSERT(line < screen->lines);
    while (above > screen->first) {
        const uint32_t next = below < screen->lines ? bk_vim_screen_next(screen, below) : below;
        const bool is_moved = around->scrolled <= 0 || around->scrolled >= least;
        const bool is_enough = (is_moved && extra >= off) || next >= screen->lines;
        if (is_enough && above <= end) break;
        const uint32_t before = bk_vim_screen_before(screen, above);
        const uint32_t rows = bk_vim_screen_rows(screen, before);
        around->used += rows;
        if (around->used > screen->rows) break;
        if (before >= end) around->scrolled += rows;
        if (before == end && above > end) around->scrolled -= around->end.empty;
        above = before;
        if (next >= screen->lines) continue;
        const uint32_t more = bk_vim_screen_rows(screen, next);
        around->used += more;
        if (around->used > screen->rows) break;
        if (extra < off || around->scrolled < least) {
            extra += more;
            if (next >= end) around->scrolled += more;
            if (next >= end && below < end) around->scrolled -= around->end.empty;
        }
        below = next;
    }
    BK_ASSERT(above <= line);
}

void bk_vim_screen_bottom_at(bk_vim_screen *screen, uint32_t line, bool is_put) {
    const uint32_t least = is_put ? 0U : 1U;
    screen_scroll_around around = {.used = bk_vim_screen_rows(screen, line)};
    around.end = is_put ? screen_scroll_fill(screen, line) : bk_vim_screen_bottom(screen);
    BK_ASSERT(line < screen->lines);
    if (line >= around.end.line) around.scrolled = around.used;
    if (line == around.end.line) around.scrolled -= around.end.empty;
    screen_scroll_gather(screen, line, least, &around);
    if (around.scrolled <= 0) return;
    // As few lines as show so many rows.
    uint32_t rows = 0;
    uint32_t lines = 0;
    uint32_t top = screen->top;
    while (rows < around.scrolled && top < around.end.line) {
        rows += bk_vim_screen_rows(screen, top);
        top = bk_vim_screen_next(screen, top);
        lines += 1;
    }
    const bool is_far = around.used > screen->rows || rows < around.scrolled;
    if (is_far || lines >= screen->rows) {
        bk_vim_screen_middle_at(screen, line, false, true);
    } else {
        screen->top = top < screen->lines ? top : bk_vim_screen_before(screen, screen->lines);
    }
    BK_ASSERT(screen->top < screen->lines);
}

/// `check_top_offset`: there are fewer rows than `'scrolloff'` over the line.
static bool screen_scroll_is_near_top(const bk_vim_screen *screen, uint32_t line) {
    const uint32_t off = screen_scroll_off(screen);
    uint32_t rows = 0;
    uint32_t at = line;
    BK_ASSERT(line >= screen->top);
    if ((uint64_t)line >= (uint64_t)screen->top + off) return false;
    while (rows < off && at > screen->top) {
        at = bk_vim_screen_before(screen, at);
        rows += bk_vim_screen_rows(screen, at);
    }
    BK_ASSERT(at >= screen->top);
    return rows < off;
}

/// The same under it.
static bool screen_scroll_is_near_end(
    const bk_vim_screen *screen, bk_vim_screen_end end, uint32_t line) {
    const uint32_t off = screen_scroll_off(screen);
    uint32_t rows = end.empty;
    uint32_t at = line;
    BK_ASSERT(line < screen->lines);
    BK_ASSERT(end.line <= screen->lines);
    if (line >= end.line) return true;
    if ((uint64_t)line + off < end.line) return false;
    while (rows < off) {
        at = bk_vim_screen_next(screen, at);
        if (at >= end.line) return true;
        rows += bk_vim_screen_rows(screen, at);
    }
    return false;
}

bool bk_vim_screen_fit(bk_vim_screen *screen, uint32_t line) {
    const uint64_t off = screen_scroll_off(screen);
    const uint32_t before = screen->top;
    BK_ASSERT(line < screen->lines);
    BK_ASSERT(screen->top < screen->lines);
    if (screen->top > screen->first &&
        (line < screen->top || screen_scroll_is_near_top(screen, line))) {
        const uint32_t half = screen->rows / 2U;
        const uint32_t far = half > 3U ? half - 1U : 2U;
        if (screen->top + off >= (uint64_t)line + far) {
            bk_vim_screen_middle_at(screen, line, false, false);
            return screen->top != before;
        }
        bk_vim_screen_top_at(screen, line, false);
    }
    const bk_vim_screen_end end = bk_vim_screen_bottom(screen);
    if (end.line >= screen->lines || !screen_scroll_is_near_end(screen, end, line)) {
        return screen->top != before;
    }
    if (line + 1U + off <= (uint64_t)end.line + screen->rows + 1U) {
        bk_vim_screen_bottom_at(screen, line, false);
    } else {
        bk_vim_screen_middle_at(screen, line, false, false);
    }
    return screen->top != before;
}

uint32_t bk_vim_screen_correct(const bk_vim_screen *screen, uint32_t line) {
    uint32_t above = screen_scroll_off(screen); // The rows that it needs on each side.
    uint32_t below = above;
    const bk_vim_screen_end end = bk_vim_screen_bottom(screen);
    if (screen->top == screen->first) {
        above = 0;
        below = below < screen->rows / 2U ? below : screen->rows / 2U;
    }
    if (end.line == screen->lines) {
        const uint32_t half = (screen->rows - 1U) / 2U;
        above = above < half ? above : half;
        below = 0;
    }
    if (line >= (uint64_t)screen->top + above && (uint64_t)line + below < end.line) return line;
    if (end.line <= screen->top) return screen->top;
    uint32_t first = screen->top;
    uint32_t last = bk_vim_screen_before(screen, end.line);
    uint32_t over = 0;
    uint32_t under = 0;
    while ((over < above || under < below) && first < last) {
        if (under < below && (under <= over || over >= above)) {
            under += bk_vim_screen_rows_all(screen, last);
            last = bk_vim_screen_before(screen, last);
        }
        if (over < above && (over < under || under >= below)) {
            over += bk_vim_screen_rows(screen, first);
            first = bk_vim_screen_next(screen, first);
        }
    }
    BK_ASSERT(last < screen->lines);
    if (first >= last) return last;
    if (line < first && screen->top > screen->first) return first;
    return line > last && end.line < screen->lines ? last : line;
}

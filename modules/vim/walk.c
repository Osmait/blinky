#define BLK_UNSTABLE
#include "vim/walk.h"

#include "base/assert.h"

#include "vim/letters.h"
#include "vim/lines.h"
#include "vim/near.h"
#include "vim/structs.h"

#include <stdbool.h>
#include <stddef.h>
#include <stdint.h>

bk_vim_walk bk_vim_walk_open(const bk_vim_window *window, bk_vim_place at, bool is_big) {
    BK_ASSERT(window->buffer != NULL);
    bk_vim_walk walk = {.window = window, .is_big = is_big};
    bk_vim_walk_to(&walk, at);
    BK_ASSERT(walk.at.row == at.row);
    return walk;
}

void bk_vim_walk_to(bk_vim_walk *walk, bk_vim_place at) {
    BK_ASSERT(walk->window != NULL);
    walk->line = bk_vim_near_open(walk->window, at.row);
    walk->at = at;
    if (at.column > walk->line.size) walk->at.column = walk->line.size;
    BK_ASSERT(walk->at.column <= walk->line.size);
}

bk_vim_step bk_vim_walk_on(bk_vim_walk *walk) {
    BK_ASSERT(walk->at.column <= walk->line.size);
    if (walk->at.column < walk->line.size) {
        walk->at.column = bk_vim_near_after(&walk->line, walk->at.column);
        return walk->at.column < walk->line.size ? BK_VIM_STEP_LETTER : BK_VIM_STEP_END;
    }
    if (walk->at.row >= bk_vim_row_last(walk->window)) return BK_VIM_STEP_NONE;
    bk_vim_walk_to(walk, (bk_vim_place){.row = walk->at.row + 1U});
    BK_ASSERT(walk->at.column == 0);
    return BK_VIM_STEP_LINE;
}

bk_vim_step bk_vim_walk_back(bk_vim_walk *walk) {
    BK_ASSERT(walk->at.column <= walk->line.size);
    if (walk->at.column > 0) {
        walk->at.column = bk_vim_near_before(&walk->line, walk->at.column);
        return BK_VIM_STEP_LETTER;
    }
    if (walk->at.row == 0) return BK_VIM_STEP_NONE;
    bk_vim_walk_to(walk, (bk_vim_place){.row = walk->at.row - 1U, .column = BK_VIM_COLUMN_MAX});
    BK_ASSERT(walk->at.column == walk->line.size);
    return BK_VIM_STEP_LINE;
}

bk_vim_step bk_vim_walk_on_letter(bk_vim_walk *walk) {
    const bk_vim_step step = bk_vim_walk_on(walk);
    BK_ASSERT(walk->at.column <= walk->line.size);
    BK_ASSERT(step != BK_VIM_STEP_LINE || walk->at.column == 0);
    return step == BK_VIM_STEP_END ? bk_vim_walk_on(walk) : step;
}

bk_vim_step bk_vim_walk_back_letter(bk_vim_walk *walk) {
    const bk_vim_step step = bk_vim_walk_back(walk);
    BK_ASSERT(walk->at.column <= walk->line.size);
    BK_ASSERT(step != BK_VIM_STEP_END);
    return step == BK_VIM_STEP_LINE && walk->at.column != 0 ? bk_vim_walk_back(walk) : step;
}

uint32_t bk_vim_walk_letter(bk_vim_walk *walk) {
    BK_ASSERT(walk->window != NULL);
    BK_ASSERT(walk->at.column <= walk->line.size);
    if (walk->at.column >= walk->line.size) return BK_VIM_NOWHERE;
    return bk_vim_near_letter(&walk->line, walk->at.column);
}

uint32_t bk_vim_walk_kind(bk_vim_walk *walk) {
    const uint32_t letter = bk_vim_walk_letter(walk);
    BK_ASSERT(walk->window->buffer != NULL);
    BK_ASSERT(letter == BK_VIM_NOWHERE || letter <= 0x10FFFFU);
    if (letter == BK_VIM_NOWHERE) return 0;
    return bk_vim_letter_kind(&walk->window->buffer->options.keywords, letter, walk->is_big);
}

bool bk_vim_walk_is_blank(bk_vim_walk *walk) {
    BK_ASSERT(walk->window != NULL);
    BK_ASSERT(walk->at.column <= walk->line.size);
    return bk_vim_near_is_blank(&walk->line, walk->at.column);
}

static bool walk_is_line_change(bk_vim_step step) {
    return step == BK_VIM_STEP_LINE || step == BK_VIM_STEP_END;
}

static bool walk_is_on_empty(const bk_vim_walk *walk) {
    BK_ASSERT(walk->at.column <= walk->line.size);
    return walk->at.column == 0 && walk->line.size == 0;
}

/// Goes over the letters of one kind. False if the text ended.
static bool walk_pass(bk_vim_walk *walk, uint32_t kind, bool is_forward) {
    BK_ASSERT(walk->window != NULL);
    while (bk_vim_walk_kind(walk) == kind) {
        const bk_vim_step step = is_forward ? bk_vim_walk_on(walk) : bk_vim_walk_back(walk);
        if (step == BK_VIM_STEP_NONE) return false;
    }
    BK_ASSERT(walk->at.column <= walk->line.size);
    return true;
}

/// One word forward or back, over its letters and the blanks after it. True if it has to stop
/// there whatever the count is.
static bool walk_over(bk_vim_walk *walk, uint32_t kind, bool is_forward, bool stops_at_end) {
    BK_ASSERT(walk->window != NULL);
    while (kind != 0 && bk_vim_walk_kind(walk) == kind) {
        const bk_vim_step step = is_forward ? bk_vim_walk_on(walk) : bk_vim_walk_back(walk);
        if (step == BK_VIM_STEP_NONE || (walk_is_line_change(step) && stops_at_end)) return true;
    }
    while (bk_vim_walk_kind(walk) == 0) {
        if (walk_is_on_empty(walk)) break;
        const bk_vim_step step = is_forward ? bk_vim_walk_on(walk) : bk_vim_walk_back(walk);
        if (step == BK_VIM_STEP_NONE || (walk_is_line_change(step) && stops_at_end)) return true;
    }
    BK_ASSERT(walk->at.column <= walk->line.size);
    return false;
}

bool bk_vim_word_next(bk_vim_walk *walk, uint32_t count, bool stops_at_end) {
    BK_ASSERT(count > 0);
    BK_ASSERT(walk->window != NULL);
    for (uint32_t left = count; left > 0; left -= 1) {
        const uint32_t kind = bk_vim_walk_kind(walk);
        const bool is_last_row = walk->at.row == bk_vim_row_last(walk->window);
        const bk_vim_step step = bk_vim_walk_on(walk);
        if (step == BK_VIM_STEP_NONE || (walk_is_line_change(step) && is_last_row)) return false;
        const bool ends = stops_at_end && left == 1;
        if (walk_is_line_change(step) && ends) return true;
        if (walk_over(walk, kind, true, ends)) return true;
    }
    return true;
}

bool bk_vim_word_end(bk_vim_walk *walk, uint32_t count, bool stops, bool stops_at_empty) {
    BK_ASSERT(count > 0);
    BK_ASSERT(walk->window != NULL);
    for (uint32_t left = count; left > 0; left -= 1) {
        const bool may_stay = stops && left == count;
        const uint32_t kind = bk_vim_walk_kind(walk);
        if (bk_vim_walk_on(walk) == BK_VIM_STEP_NONE) return false;
        if (bk_vim_walk_kind(walk) == kind && kind != 0) {
            if (!walk_pass(walk, kind, true)) return false;
        } else if (!may_stay || kind == 0) {
            bool is_empty = false;
            while (bk_vim_walk_kind(walk) == 0 && !is_empty) {
                is_empty = walk_is_on_empty(walk) && stops_at_empty;
                if (!is_empty && bk_vim_walk_on(walk) == BK_VIM_STEP_NONE) return false;
            }
            if (is_empty) continue;
            if (!walk_pass(walk, bk_vim_walk_kind(walk), true)) return false;
        }
        (void)bk_vim_walk_back(walk);
    }
    return true;
}

bool bk_vim_word_before(bk_vim_walk *walk, uint32_t count, bool stops) {
    BK_ASSERT(count > 0);
    BK_ASSERT(walk->window != NULL);
    for (uint32_t left = count; left > 0; left -= 1) {
        const bool may_stay = stops && left == count;
        const uint32_t kind = bk_vim_walk_kind(walk);
        if (bk_vim_walk_back(walk) == BK_VIM_STEP_NONE) return false;
        if (!may_stay || kind == bk_vim_walk_kind(walk) || kind == 0) {
            bool is_empty = false;
            while (bk_vim_walk_kind(walk) == 0 && !is_empty) {
                is_empty = walk_is_on_empty(walk);
                if (!is_empty && bk_vim_walk_back(walk) == BK_VIM_STEP_NONE) return true;
            }
            if (is_empty) continue;
            if (!walk_pass(walk, bk_vim_walk_kind(walk), false)) return true;
        }
        (void)bk_vim_walk_on(walk);
    }
    return true;
}

bool bk_vim_word_end_before(bk_vim_walk *walk, uint32_t count, bool stops_at_end) {
    BK_ASSERT(count > 0);
    BK_ASSERT(walk->window != NULL);
    for (uint32_t left = count; left > 0; left -= 1) {
        const uint32_t kind = bk_vim_walk_kind(walk);
        const bk_vim_step step = bk_vim_walk_back(walk);
        if (step == BK_VIM_STEP_NONE) return false;
        if (stops_at_end && step == BK_VIM_STEP_LINE) return true;
        if (walk_over(walk, kind, false, stops_at_end)) return true;
    }
    return true;
}

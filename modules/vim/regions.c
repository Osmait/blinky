#define BLK_UNSTABLE
#include "vim/regions.h"

#include "base/assert.h"

#include "vim/key.h"
#include "vim/lines.h"
#include "vim/scratch.h"
#include "vim/structs.h"
#include "vim/targets.h"

#include <stdbool.h>
#include <stdint.h>

/// CTRL-V after the operator: the corners of a block.
static bk_vim_region regions_block(
    const bk_vim_window *window, bk_vim_place start, bk_vim_place end) {
    const uint32_t tab_size = bk_vim_tab_size(window);
    const bk_vim_text first = bk_vim_line(window, start.row);
    const bk_vim_text last = bk_vim_line(window, end.row);
    const uint32_t a = bk_vim_columns_before(first, start.column, tab_size);
    const uint32_t b = bk_vim_columns_before(last, end.column, tab_size);
    const bool is_first = a > b; // Which one is at the right.
    const bk_vim_text line = is_first ? first : last;
    const uint32_t column = is_first ? start.column : end.column;
    uint32_t right = is_first ? a : b;
    BK_ASSERT(start.row <= end.row);
    if (column < line.size) {
        const uint32_t after = bk_vim_step_after(line, column);
        right += bk_vim_letter_columns(line, column, after, right, tab_size) - 1U;
    }
    BK_ASSERT(right >= a);
    BK_ASSERT(right >= b);
    return (bk_vim_region){.start = {.row = start.row},
        .end = {.row = end.row},
        .left = is_first ? b : a,
        .right = right,
        .kind = BK_VIM_BLOCK,
        .is_inclusive = true};
}

/// Whether there are only blanks before a place, and after another one.
static bool regions_starts_line(const bk_vim_window *window, bk_vim_place place) {
    const bk_vim_text line = bk_vim_line(window, place.row);
    BK_ASSERT(place.row <= bk_vim_row_last(window));
    BK_ASSERT(place.column <= line.size);
    return bk_vim_blanks(line) >= place.column;
}

static bool regions_ends_line(const bk_vim_window *window, bk_vim_place place, bool is_inclusive) {
    const bk_vim_text line = bk_vim_line(window, place.row);
    uint32_t at = place.column;
    BK_ASSERT(at <= line.size);
    if (at < line.size && is_inclusive) at = bk_vim_step_after(line, at);
    const bk_vim_text rest = bk_vim_text_part(line, at, line.size);
    BK_ASSERT(rest.size <= line.size);
    return bk_vim_blanks(rest) == rest.size;
}

bk_vim_region bk_vim_region_to(const bk_vim_window *window, bk_vim_operator op, bk_vim_place from,
    const bk_vim_target *target) {
    const uint32_t force = window->pending.force;
    const bool is_after = bk_vim_place_is_before(target->place, from);
    bk_vim_region region = {.start = is_after ? target->place : from,
        .end = is_after ? from : target->place,
        .kind = target->reach == BK_VIM_BY_LINES ? BK_VIM_LINES : BK_VIM_CHARS,
        .is_inclusive = target->reach == BK_VIM_INCLUSIVE,
        .is_big = target->is_big};
    BK_ASSERT(region.start.row <= region.end.row);
    if (force == 'v') {
        region.is_inclusive = region.kind == BK_VIM_CHARS && !region.is_inclusive;
        region.kind = BK_VIM_CHARS;
    } else if (force == 'V') {
        region.kind = BK_VIM_LINES;
    } else if (force != 0) {
        BK_ASSERT(force == BK_VIM_CTRL('v'));
        region = regions_block(window, region.start, region.end);
        region.is_big = target->is_big;
        return region;
    }
    if (region.kind == BK_VIM_LINES) {
        region.is_inclusive = false;
        return region;
    }
    if (force != 0) return region;
    const bool has_lines = region.end.row > region.start.row;
    if (!region.is_inclusive && !target->is_exact && region.end.column == 0 && has_lines) {
        // It ends in the line before, and takes whole lines if it starts one.
        region.is_adjusted = true;
        region.end.row -= 1U;
        if (regions_starts_line(window, region.start)) {
            region.kind = BK_VIM_LINES;
            return region;
        }
        const bk_vim_text line = bk_vim_line(window, region.end.row);
        region.is_inclusive = line.size > 0;
        if (line.size > 0) region.end.column = bk_vim_step_before(line, line.size);
    }
    if (op == BK_VIM_OP_DELETE && region.end.row > region.start.row &&
        regions_ends_line(window, region.end, region.is_inclusive) &&
        regions_starts_line(window, region.start)) {
        region.kind = BK_VIM_LINES;
        region.is_inclusive = false;
    }
    return region;
}

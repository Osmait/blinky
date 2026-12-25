#define BLK_UNSTABLE
#include "vim/regions.h"

#include "base/assert.h"

#include "vim/folds.h"
#include "vim/key.h"
#include "vim/lines.h"
#include "vim/near.h"
#include "vim/structs.h"
#include "vim/targets.h"

#include <stdbool.h>
#include <stdint.h>

/// CTRL-V after the operator: the corners of a block. A tab that starts before the other end may
/// end after it. A `$` takes each line to its end, and for Vim also one that was typed before.
static bk_vim_region regions_block(
    const bk_vim_window *window, bk_vim_place start, bk_vim_place end) {
    uint32_t a = 0;
    uint32_t b = 0;
    uint32_t a_last = 0;
    uint32_t b_last = 0;
    BK_ASSERT(start.row <= end.row);
    bk_vim_letter_edges(window, start, &a, &a_last);
    bk_vim_letter_edges(window, end, &b, &b_last);
    const bool to_end = window->want == BK_VIM_COLUMN_MAX;
    const uint32_t right = a_last > b_last ? a_last : b_last;
    BK_ASSERT(right >= a);
    BK_ASSERT(right >= b);
    return (bk_vim_region){.start = {.row = start.row},
        .end = {.row = end.row},
        .left = a < b ? a : b,
        .right = to_end ? BK_VIM_COLUMN_MAX : right,
        .kind = BK_VIM_BLOCK,
        .is_inclusive = true};
}

/// Whether there are only blanks before a place, and after another one.
static bool regions_starts_line(const bk_vim_window *window, bk_vim_place place) {
    BK_ASSERT(place.row <= bk_vim_row_last(window));
    BK_ASSERT(place.column <= bk_vim_line_size(window, place.row));
    return bk_vim_first_letter(window, place.row) >= place.column;
}

static bool regions_ends_line(const bk_vim_window *window, bk_vim_place place, bool is_inclusive) {
    bk_vim_near line = bk_vim_near_open(window, place.row);
    uint32_t at = place.column;
    BK_ASSERT(at <= line.size);
    if (at < line.size && is_inclusive) at = bk_vim_near_after(&line, at);
    while (bk_vim_near_is_blank(&line, at)) at += 1;
    BK_ASSERT(at <= line.size);
    return at == line.size;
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
        const uint32_t first = bk_vim_fold_of(window, region.start.row).first;
        const uint32_t last = bk_vim_fold_of(window, region.end.row).last;
        if (first < region.start.row) region.start = (bk_vim_place){.row = first};
        if (last > region.end.row) region.end = (bk_vim_place){.row = last};
        region.is_inclusive = false;
        return region;
    }
    const bool has_lines = region.end.row > region.start.row;
    if (!region.is_inclusive && !target->is_exact && region.end.column == 0 && has_lines) {
        // It ends in the line before, and takes whole lines if it starts one.
        region.is_adjusted = true;
        region.end.row -= 1U;
        if (regions_starts_line(window, region.start)) {
            region.kind = BK_VIM_LINES;
            return region;
        }
        region.is_inclusive = bk_vim_line_size(window, region.end.row) > 0;
        region.end.column = bk_vim_last_column(window, region.end.row);
    }
    // A motion that `v` made of letters does not go to whole lines this way.
    if (op == BK_VIM_OP_DELETE && force == 0 && region.end.row > region.start.row &&
        regions_ends_line(window, region.end, region.is_inclusive) &&
        regions_starts_line(window, region.start)) {
        region.kind = BK_VIM_LINES;
        region.is_inclusive = false;
    }
    return region;
}

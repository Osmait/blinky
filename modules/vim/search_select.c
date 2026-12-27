// `gn` and `gN`: `current_search` of Vim. It looks back and then forward, or the other way, so a
// match where the cursor is counts too.
#define BLK_UNSTABLE
#include "vim/search.h"

#include "base/assert.h"

#include "vim/events.h"
#include "vim/kept.h"
#include "vim/lines.h"
#include "vim/matches.h"
#include "vim/normal.h"
#include "vim/operators.h"
#include "vim/pending.h"
#include "vim/scratch.h"
#include "vim/structs.h"
#include "vim/walk.h"

#include <stdbool.h>
#include <stddef.h>
#include <stdint.h>

bk_vim_search_ends bk_vim_search_ends_of(
    const bk_vim_window *window, const bk_vim_match *match, bool by_end) {
    const bk_vim_place start = bk_vim_place_of(window, match->start);
    const bk_vim_place end = bk_vim_place_of(window, match->end);
    BK_ASSERT(match->start <= match->end);
    BK_ASSERT(end.row <= bk_vim_row_last(window));
    const bool takes_end = match->takes_end;
    if (!by_end || (match->end == match->start && !takes_end)) {
        return (bk_vim_search_ends){.place = start, .other = end, .takes_end = takes_end};
    }
    bk_vim_place last = end;
    if (takes_end) {
        BK_ASSERT(end.column == bk_vim_line_size(window, end.row));
    } else if (end.column == 0) {
        last.row = end.row == 0 ? 0U : end.row - 1U;
        last.column = bk_vim_line_size(window, last.row);
    } else {
        last.column = bk_vim_letter_before(window, end);
    }
    return (bk_vim_search_ends){.place = last, .other = start, .takes_end = takes_end};
}

static bk_vim_place search_select_step(
    const bk_vim_window *window, bk_vim_place from, bool is_back) {
    bk_vim_walk walk = bk_vim_walk_open(window, from, false);
    BK_ASSERT(from.row <= bk_vim_row_last(window));
    if (is_back) {
        (void)bk_vim_walk_back_letter(&walk);
    } else {
        (void)bk_vim_walk_on_letter(&walk);
    }
    BK_ASSERT(walk.at.row <= bk_vim_row_last(window));
    return walk.at;
}

/// The last place of a match that ends here. Before the start of a line it is the end of the last
/// one.
static bk_vim_place search_select_last(const bk_vim_window *window, bk_vim_place end) {
    BK_ASSERT(end.row <= bk_vim_row_last(window));
    if (end.column > 0) return search_select_step(window, end, true);
    BK_ASSERT(end.row > 0);
    return (bk_vim_place){.row = end.row - 1U, .column = bk_vim_line_size(window, end.row - 1U)};
}

typedef struct search_select_turn {
    bool is_forward;
    bool by_end;
    bool wraps;
    bool is_whole;
    uint32_t count;
} search_select_turn;

/// Some matches, each one from the last. None if there are not so many.
static bk_vim_found search_select_go(
    bk_vim_window *window, const search_select_turn *turn, bk_vim_search_ends *ends) {
    bk_vim_seek seek = {.from = ends->place,
        .is_forward = turn->is_forward,
        .wraps = turn->wraps,
        .is_whole = turn->is_whole,
        .by_end = turn->by_end};
    uint32_t first = BK_VIM_NOWHERE;
    BK_ASSERT(turn->count > 0);
    for (uint32_t left = turn->count; left > 0; left -= 1) {
        bk_vim_match match = {0};
        bool has_wrapped = false;
        const bk_vim_found found = bk_vim_seek_find(window, &seek, &match, &has_wrapped);
        if (found != BK_VIM_FOUND_ONE) return found;
        *ends = bk_vim_search_ends_of(window, &match, turn->by_end);
        left = bk_vim_seek_left(turn->count, left, match.start, &first);
        seek.from = ends->place;
        seek.by_end = false;
        seek.is_whole = false;
    }
    BK_ASSERT(ends->place.row <= bk_vim_row_last(window));
    return BK_VIM_FOUND_ONE;
}

/// The match where the cursor is, or the next one. `skips` leaves out the first of both turns.
static bk_vim_found search_select_find(
    bk_vim_window *window, bool is_back, bool skips, bk_vim_search_ends *ends) {
    const uint32_t count = bk_vim_count(window);
    const bool wraps = window->vim->options.wraps_scan;
    bk_vim_match match = {0};
    bool has_wrapped = false;
    const bk_vim_seek first = {.is_forward = true, .is_whole = true};
    BK_ASSERT(count > 0);
    const bk_vim_found any = bk_vim_seek_find(window, &first, &match, &has_wrapped);
    if (any != BK_VIM_FOUND_ONE) return any;
    const bool is_empty = match.start == match.end && !match.takes_end;
    if (!skips) {
        const search_select_turn there = {
            .is_forward = is_back, .by_end = !is_back && !is_empty, .count = 1};
        const bk_vim_found is_there = search_select_go(window, &there, ends);
        if (is_there == BK_VIM_FOUND_SLOW) return is_there;
        if (is_there == BK_VIM_FOUND_NONE) {
            // It looks from the start of the text, or from its end.
            const uint32_t last = bk_vim_row_last(window);
            ends->place = (bk_vim_place){0};
            if (is_back) {
                ends->place = (bk_vim_place){.row = last, .column = bk_vim_line_size(window, last)};
            } else {
                const search_select_turn from_start = {
                    .is_forward = true, .wraps = wraps, .is_whole = true, .count = count};
                return search_select_go(window, &from_start, ends);
            }
        }
    }
    const search_select_turn back = {
        .is_forward = !is_back, .by_end = is_back && !is_empty, .wraps = wraps, .count = count};
    BK_ASSERT(ends->place.row <= bk_vim_row_last(window));
    return search_select_go(window, &back, ends);
}

bool bk_vim_search_select(bk_vim_window *window, bool is_back) {
    const bk_vim_kept *pattern = &window->vim->search.pattern;
    const bool is_visual = bk_vim_is_visual(window->mode);
    const bk_vim_place cursor = bk_vim_place_of(window, window->cursor);
    const bk_vim_place anchor = is_visual ? bk_vim_place_of(window, window->anchor) : cursor;
    if (pattern->size == 0) {
        bk_vim_fail(window, BK_VIM_TEXT("E35: No previous regular expression"), (bk_vim_text){0});
        return false;
    }
    if (!bk_vim_match_set(window, bk_vim_kept_text(pattern), BK_VIM_CASE_USUAL)) return false;
    const bool skips = !is_back && is_visual && bk_vim_place_is_before(cursor, anchor);
    bk_vim_search_ends ends = {.place = cursor, .other = cursor};
    if (is_visual) ends.place = search_select_step(window, cursor, is_back);
    ends.other = ends.place;
    const bk_vim_found found = search_select_find(window, is_back, skips, &ends);
    if (found == BK_VIM_FOUND_SLOW) return bk_vim_match_slow(window);
    if (found == BK_VIM_FOUND_NONE) {
        bk_vim_fail(window, BK_VIM_TEXT("E486: Pattern not found: "), bk_vim_kept_text(pattern));
        return false;
    }
    window->vim->search.is_shown = true;
    bk_vim_search_tell(window);
    const bk_vim_place start = is_visual ? anchor : ends.place;
    bk_vim_place end = ends.other;
    if (!is_back && ends.takes_end && !skips) {
        BK_ASSERT(end.row == bk_vim_row_last(window)); // The end of the line is its last place.
    } else if (!is_back && bk_vim_place_is_before(start, end)) {
        end = skips ? ends.place : search_select_last(window, end);
    } else if (!is_back && is_visual && bk_vim_place_is_before(end, start)) {
        end = ends.place;
    }
    BK_ASSERT(end.row <= bk_vim_row_last(window));
    if (window->pending.op != BK_VIM_OP_NONE) {
        const bool is_turned = bk_vim_place_is_before(end, start);
        const bk_vim_region region = {.start = is_turned ? end : start,
            .end = is_turned ? start : end,
            .is_inclusive = true,
            .is_visual = true};
        window->cursor = bk_vim_byte_of(window, region.start);
        return bk_vim_operate_pending(window, &region);
    }
    (void)bk_vim_want(window); // `j` goes to the column of before, as in Vim.
    window->mode = BK_VIM_VISUAL;
    window->block_columns = 0;
    window->anchor = bk_vim_byte_of(window, start);
    window->cursor = bk_vim_byte_of(window, end);
    BK_ASSERT(window->anchor <= bk_vim_size(window));
    return bk_vim_ended(window, true);
}

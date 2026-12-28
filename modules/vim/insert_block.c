// `I` and `A` over a block.
#define BLK_UNSTABLE
#include "base/assert.h"
#include "base/seen.h"

#include "vim/edits.h"
#include "vim/insert.h"
#include "vim/insert_parts.h"
#include "vim/lines.h"
#include "vim/near.h"
#include "vim/room.h"
#include "vim/scratch.h"
#include "vim/structs.h"

#include <stdbool.h>
#include <stddef.h>
#include <stdint.h>

/// Makes a row ready for text at a column. A short one gets spaces with `A`, and `I` leaves it out.
/// A tab that the column cuts is spaces from now on, and a wide letter goes one column to the
/// right. False if the row stays out.
static bool block_prepare(
    const bk_vim_window *window, bk_vim_edits *edits, uint32_t row, uint32_t column, bool fills) {
    bk_vim_near line = bk_vim_near_open(window, row);
    const uint32_t tab_size = bk_vim_tab_size(window);
    const uint32_t start = line.start;
    const uint32_t columns = bk_vim_near_columns(&line, line.size, tab_size);
    bk_vim_build build = bk_vim_build_open(edits->scratch);
    BK_ASSERT(tab_size > 0);
    if (column == BK_VIM_COLUMN_MAX) return true;
    if (columns < column) {
        if (!fills) return false;
        bk_vim_build_fill(&build, ' ', column - columns);
        bk_vim_edits_add(edits, start + line.size, start + line.size, bk_vim_build_text(&build));
        return true;
    }
    const uint32_t at = bk_vim_near_at_column(&line, column, tab_size, true);
    BK_ASSERT(at <= line.size);
    if (at == line.size) return true;
    const bool is_tab = bk_vim_near_byte(&line, at) == '\t';
    const uint32_t before = bk_vim_near_columns(&line, at, tab_size);
    if (before >= column) return true;
    const uint32_t width = bk_vim_near_width(&line, at, before, tab_size);
    bk_vim_build_fill(&build, ' ', is_tab ? width : column - before);
    const uint32_t end = start + at + (is_tab ? 1U : 0U);
    bk_vim_edits_add(edits, start + at, end, bk_vim_build_text(&build));
    return true;
}

static uint32_t block_place(const bk_vim_window *window, uint32_t row, uint32_t column) {
    BK_ASSERT(row <= bk_vim_row_last(window));
    if (column == BK_VIM_COLUMN_MAX) return bk_vim_line_end(window, row);
    const uint32_t start = bk_vim_line_start(window, row);
    const uint32_t at = bk_vim_column_byte(window, row, column, true);
    BK_ASSERT(at <= bk_vim_line_size(window, row));
    return start + at;
}

bool bk_vim_insert_block(
    bk_vim_window *window, const bk_vim_region *region, bool is_append, uint32_t count) {
    struct blk_vim *vim = window->vim;
    const uint32_t first = region->start.row;
    const uint32_t rows = region->end.row - first + 1U;
    uint32_t column = region->left;
    BK_ASSERT(region->kind == BK_VIM_BLOCK);
    BK_ASSERT(count > 0);
    if (is_append) {
        column = region->right == BK_VIM_COLUMN_MAX ? BK_VIM_COLUMN_MAX : region->right + 1U;
    }
    if (rows > vim->block_places_max) {
        vim->scratch.is_full = true;
        return false;
    }
    uint32_t *places = bk_vim_scratch_take(&vim->scratch, (uint64_t)rows * sizeof(uint32_t));
    if (places == NULL) return false;
    bk_vim_edits edits = bk_vim_edits_open(window);
    bk_vim_insert_rows taken = {.places = places};
    for (uint32_t row = first; row <= region->end.row; row += 1) {
        const uint32_t used = vim->scratch.used;
        const uint32_t edits_before = edits.count;
        if (block_prepare(window, &edits, row, column, is_append)) {
            places[taken.count] = row;
            taken.count += 1;
        }
        if (edits.count == edits_before && !vim->scratch.is_full) {
            bk_vim_scratch_return(&vim->scratch, used);
        }
    }
    if (taken.count == 0) return false;
    window->change_next_cursor = block_place(window, first, column);
    bk_vim_change_begin(window);
    bool is_done = edits.count == 0 || bk_vim_edits_apply(window, &edits);
    for (uint32_t index = 0; index < taken.count && is_done; index += 1) {
        places[index] = block_place(window, places[index], column);
    }
    const bk_vim_insert_kind kind = is_append ? BK_VIM_INSERT_BLOCK_END : BK_VIM_INSERT_BLOCK;
    is_done = is_done && bk_vim_insert_open_rows(window, kind, count, &taken);
    if (is_done) {
        window->insert.block_origin = block_place(window, first, region->left);
    } else {
        bk_vim_change_end(window);
    }
    return is_done;
}

bool bk_vim_insert_rows_wait(bk_vim_window *window, uint32_t bytes) {
    bk_vim_insert *insert = &window->insert;
    uint32_t *places = window->vim->block_places;
    const uint32_t count = insert->block_count;
    if (count == 0) return true;
    BK_ASSERT(window->vim->block_window == window->id);
    BK_ASSERT(insert->block_main == 0);
    BK_ASSERT(places[0] == window->cursor);
    const bk_vim_place at = bk_vim_place_of(window, window->cursor);
    const uint32_t start = insert->start_first < window->cursor ? insert->start_first
                                                                : window->cursor;
    const uint32_t typed = window->cursor - start;
    if (bk_vim_place_of(window, start).row != at.row) { // The app wrote lines, which stay in all.
        bk_vim_insert_alone(window);
        return true;
    }
    // Also with one row, which has no edit here: the places are not put back if the next one has no
    // room, and the key is done again.
    if (typed > 0 && !bk_vim_room_ask(window, (uint64_t)count + 1U, bytes)) return false;
    if (typed > 0 && count > 1) {
        bk_vim_edits edits = bk_vim_edits_open(window);
        for (uint32_t row = 1; row < count; row += 1) {
            bk_vim_edits_add(&edits, places[row] - typed, places[row], (bk_vim_text){0});
        }
        if (!bk_vim_edits_apply(window, &edits)) return false;
    }
    // From now on the places are the ones that they would have with nothing typed in any row.
    for (uint32_t row = 0; row < count; row += 1) places[row] -= (row + 1U) * typed;
    const uint32_t size = bk_vim_line_size(window, at.row);
    insert->block_count = 0;
    insert->rows_waiting = count;
    insert->rows_first = at.row;
    insert->rows_size = size - typed;
    insert->rows_last = bk_vim_row_last(window);
    insert->rows_rest = bk_vim_size(window) - size;
    return true;
}

/// What the first line of the rows that wait has more than before, from where the insert started.
/// Nothing with a line break, which changes only that line, or if the cursor ends in another one.
static bk_vim_text block_grown(const bk_vim_window *window, uint32_t *grown) {
    const bk_vim_insert *insert = &window->insert;
    BK_ASSERT(insert->rows_waiting > 0);
    BK_ASSERT(insert->block_count == 0);
    *grown = 0;
    if (bk_vim_row_last(window) != insert->rows_last) return (bk_vim_text){0};
    bk_vim_near line = bk_vim_near_open(window, insert->rows_first);
    const bool is_there = insert->kind == BK_VIM_INSERT_BLOCK_CHANGE ||
                          bk_vim_place_of(window, window->cursor).row == insert->rows_first;
    if (!is_there || bk_vim_size(window) - line.size != insert->rows_rest) return (bk_vim_text){0};
    const uint32_t from = window->vim->block_places[0] - line.start;
    if (line.size <= insert->rows_size || from >= line.size) return (bk_vim_text){0};
    *grown = line.size - insert->rows_size;
    BK_SEEN(VIM_ROWS_GROW);
    const uint32_t to = *grown < line.size - from ? from + *grown : line.size;
    // The letters may be others now, and none goes by halves.
    return bk_vim_copy(window, line.start + bk_vim_near_start(&line, from),
        line.start + bk_vim_near_start(&line, to));
}

bk_vim_edits_line bk_vim_insert_line(const bk_vim_window *window) {
    const bool is_change = window->insert.kind == BK_VIM_INSERT_BLOCK_CHANGE;
    BK_ASSERT(window->insert.block_count + window->insert.rows_waiting > 0);
    BK_ASSERT(window->vim->block_window == window->id);
    return is_change ? BK_VIM_EDITS_OF_FIRST : BK_VIM_EDITS_OF_LAST;
}

bool bk_vim_insert_rows_end(bk_vim_window *window) {
    bk_vim_insert *insert = &window->insert;
    uint32_t *places = window->vim->block_places;
    const uint32_t count = insert->rows_waiting;
    if (count == 0 || window->vim->block_window != window->id) return true;
    BK_ASSERT(insert->block_count == 0);
    BK_ASSERT(count <= window->vim->block_places_max);
    uint32_t grown = 0;
    const bk_vim_text text = block_grown(window, &grown);
    if (text.size == 0) return !window->vim->scratch.is_full;
    bk_vim_edits edits = bk_vim_edits_open(window);
    edits.line = bk_vim_insert_line(window);
    // The rows are as before the insert, so the last one is read again.
    if (edits.line == BK_VIM_EDITS_OF_LAST) insert->has_kept_line = false;
    for (uint32_t row = 1; row < count; row += 1) {
        bk_vim_edits_add(&edits, places[row] + grown, places[row] + grown, text);
    }
    if (count > 1 && !bk_vim_edits_apply(window, &edits)) return false;
    for (uint32_t row = 1; row < count; row += 1) places[row] += grown + (row * text.size);
    if (insert->start > places[0]) insert->start = places[0];
    places[0] = window->cursor;
    insert->block_count = count; // They have all the same again, and the marks go up to the last.
    insert->rows_waiting = 0;
    return true;
}

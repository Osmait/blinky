// `I` and `A` over a block.
#define BLK_UNSTABLE
#include "base/assert.h"

#include "vim/edits.h"
#include "vim/insert.h"
#include "vim/lines.h"
#include "vim/near.h"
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

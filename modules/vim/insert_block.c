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

/// What a row needs for text at a column: `before` blanks, and `after` them the ones of a tab that
/// the column cuts, which goes away. A wide letter goes one column to the right.
typedef struct block_blanks {
    uint32_t before;
    uint32_t after;
    uint32_t tab_bytes;
} block_blanks;

/// `at` is the letter that has the column, or the end of a line that is shorter.
static block_blanks block_blanks_of(
    const bk_vim_window *window, bk_vim_near *line, uint32_t at, uint32_t column) {
    const uint32_t tab_size = bk_vim_tab_size(window);
    const uint32_t before = bk_vim_near_columns(line, at, tab_size);
    block_blanks blanks = {0};
    BK_ASSERT(at <= line->size);
    BK_ASSERT(column != BK_VIM_COLUMN_MAX);
    if (before >= column) return blanks;
    blanks.before = column - before;
    if (at == line->size || bk_vim_near_byte(line, at) != '\t') return blanks;
    const uint32_t width = bk_vim_near_width(line, at, before, tab_size);
    BK_ASSERT(width > blanks.before);
    blanks.after = width - blanks.before;
    blanks.tab_bytes = 1;
    return blanks;
}

/// Makes the first row ready for text at a column. The others get their blanks with the text, at
/// the end: with nothing typed they stay as they were. `waits` says that there is one of those.
/// False if the row stays out, as a short one of `I`.
static bool block_prepare(const bk_vim_window *window, bk_vim_edits *edits, uint32_t row,
    uint32_t column, bool is_append, bool *waits) {
    bk_vim_near line = bk_vim_near_open(window, row);
    const uint32_t tab_size = bk_vim_tab_size(window);
    BK_ASSERT(tab_size > 0);
    if (column == BK_VIM_COLUMN_MAX) return true;
    const bool is_short = bk_vim_near_columns(&line, line.size, tab_size) < column;
    if (is_short && !is_append) return false;
    const uint32_t at = is_short ? line.size : bk_vim_near_at_column(&line, column, tab_size, true);
    const block_blanks blanks = block_blanks_of(window, &line, at, column);
    if (blanks.before == 0) return true;
    if (waits != NULL) {
        *waits = true;
        return true;
    }
    bk_vim_build build = bk_vim_build_open(edits->scratch);
    bk_vim_build_fill(&build, ' ', blanks.before + blanks.after);
    const uint32_t place = line.start + at;
    bk_vim_edits_add(edits, place, place + blanks.tab_bytes, bk_vim_build_text(&build));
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
    bool waits = false;
    for (uint32_t row = first; row <= region->end.row; row += 1) {
        const uint32_t used = vim->scratch.used;
        const uint32_t edits_before = edits.count;
        if (block_prepare(window, &edits, row, column, is_append, row == first ? NULL : &waits)) {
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
        window->insert.rows_at_end = column == BK_VIM_COLUMN_MAX;
        if (waits) window->insert.rows_columns = column;
        if (waits) is_done = bk_vim_insert_rows_wait(window, 0); // Nothing was typed: no edit.
        BK_ASSERT(is_done);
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
    insert->rows_moved = false;
    insert->rows_waiting = count;
    insert->rows_first = at.row;
    insert->rows_size = size - typed;
    const uint32_t indent = bk_vim_first_letter(window, at.row);
    const uint32_t line = bk_vim_line_start(window, at.row);
    insert->rows_indent = places[0] > line + indent ? indent : BK_VIM_NOWHERE;
    insert->rows_last = bk_vim_row_last(window);
    insert->rows_rest = bk_vim_size(window) - size;
    return true;
}

/// How many bytes CTRL-T or CTRL-D moved what was typed in the first line. With tabs a wider
/// indentation may have less of them: Vim takes a part of that line for the others then, and here
/// they stay as they are.
static int64_t block_shifted(const bk_vim_window *window) {
    const bk_vim_insert *insert = &window->insert;
    BK_ASSERT(insert->rows_waiting > 0);
    BK_ASSERT(insert->rows_first <= bk_vim_row_last(window));
    // As in Vim, what is written in the indentation takes all that the line has more.
    if (insert->rows_indent == BK_VIM_NOWHERE) return 0;
    const uint32_t now = bk_vim_first_letter(window, insert->rows_first);
    const bool is_change = insert->kind == BK_VIM_INSERT_BLOCK_CHANGE;
    return is_change || now > insert->rows_indent ? (int64_t)now - insert->rows_indent : 0;
}

/// Whether only the line of the rows that wait changed, with no line break, and the cursor is
/// there.
static bool block_is_there(const bk_vim_window *window) {
    const bk_vim_insert *insert = &window->insert;
    BK_ASSERT(insert->rows_waiting > 0);
    BK_ASSERT(insert->block_count == 0);
    if (bk_vim_row_last(window) != insert->rows_last) return false;
    const bool is_in_line = insert->kind == BK_VIM_INSERT_BLOCK_CHANGE ||
                            bk_vim_place_of(window, window->cursor).row == insert->rows_first;
    const uint32_t size = bk_vim_line_size(window, insert->rows_first);
    return is_in_line && bk_vim_size(window) - size == insert->rows_rest;
}

/// What the first line of the rows that wait has more than before, from where the insert started,
/// and without the indentation. `*grown` has that too.
static bk_vim_text block_grown(const bk_vim_window *window, uint32_t *grown) {
    const bk_vim_insert *insert = &window->insert;
    BK_ASSERT(insert->rows_waiting > 0);
    BK_ASSERT(insert->block_count == 0);
    *grown = 0;
    if (!block_is_there(window)) return (bk_vim_text){0};
    bk_vim_near line = bk_vim_near_open(window, insert->rows_first);
    const uint32_t from = window->vim->block_places[0] - line.start;
    const int64_t shifted = block_shifted(window);
    const int64_t typed = (int64_t)line.size - insert->rows_size - shifted;
    const int64_t typed_at = from + shifted;
    if (typed <= 0 || typed_at < 0 || typed_at >= line.size) return (bk_vim_text){0};
    *grown = line.size - insert->rows_size; // It may be less than before, and then it goes round.
    BK_SEEN(VIM_ROWS_GROW);
    const uint32_t first = (uint32_t)typed_at;
    const uint32_t to = typed < line.size - typed_at ? first + (uint32_t)typed : line.size;
    // The letters may be others now, and none goes by halves.
    return bk_vim_copy(window, line.start + bk_vim_near_start(&line, first),
        line.start + bk_vim_near_start(&line, to));
}

bk_vim_edits_line bk_vim_insert_line(const bk_vim_window *window) {
    const bool is_change = window->insert.kind == BK_VIM_INSERT_BLOCK_CHANGE;
    BK_ASSERT(window->insert.block_count + window->insert.rows_waiting > 0);
    BK_ASSERT(window->vim->block_window == window->id);
    return is_change ? BK_VIM_EDITS_OF_FIRST : BK_VIM_EDITS_OF_LAST;
}

/// The blanks that a row that waits gets with the text.
static block_blanks block_lacks(const bk_vim_window *window, uint32_t place) {
    const uint32_t wanted = window->insert.rows_columns;
    BK_ASSERT(place <= bk_vim_size(window));
    if (wanted == 0) return (block_blanks){0};
    const bk_vim_place at = bk_vim_place_of(window, place);
    bk_vim_near line = bk_vim_near_open(window, at.row);
    const block_blanks blanks = block_blanks_of(window, &line, at.column, wanted);
    if (blanks.before > 0) BK_SEEN(VIM_ROWS_FILL);
    if (blanks.after > 0) BK_SEEN(VIM_ROWS_CUT);
    return blanks;
}

/// The column of the other rows after an arrow that was typed before anything else, or
/// BK_VIM_COLUMN_MAX if they go on in the one that they have. For a `$A`, how much is after the
/// text.
static uint32_t block_moved_to(const bk_vim_window *window, uint32_t grown) {
    const bk_vim_insert *insert = &window->insert;
    const uint32_t start = insert->start_first;
    const uint32_t place = window->vim->block_places[0];
    const bk_vim_place at = bk_vim_place_of(window, start);
    BK_ASSERT(insert->rows_waiting > 0);
    BK_ASSERT(grown > 0);
    if (!insert->rows_moved || at.row != insert->rows_first) return BK_VIM_COLUMN_MAX;
    if (insert->kind == BK_VIM_INSERT_BLOCK_END && insert->rows_at_end) {
        const uint32_t end = bk_vim_line_end(window, at.row);
        if (start >= place || start + grown > end) return BK_VIM_COLUMN_MAX;
        const bk_vim_place after = bk_vim_place_of(window, start + grown);
        return bk_vim_columns_at(window, bk_vim_place_of(window, end)) -
               bk_vim_columns_at(window, after);
    }
    // As Vim, which does not go back from an `I`, and takes an `A` for one before its area.
    const bool is_moved = insert->kind == BK_VIM_INSERT_BLOCK       ? start > place
                          : insert->kind == BK_VIM_INSERT_BLOCK_END ? start <= insert->block_origin
                                                                    : false;
    return is_moved ? bk_vim_columns_at(window, at) : BK_VIM_COLUMN_MAX;
}

/// Puts the rows where the insert starts now. The ones that are shorter stay out.
static void block_start_again(bk_vim_window *window) {
    bk_vim_insert *insert = &window->insert;
    uint32_t *places = window->vim->block_places;
    if (!block_is_there(window)) return;
    const uint32_t size = bk_vim_line_size(window, insert->rows_first);
    if (size <= insert->rows_size) return;
    const uint32_t grown = size - insert->rows_size;
    const uint32_t column = block_moved_to(window, grown);
    insert->rows_moved = false;
    if (column == BK_VIM_COLUMN_MAX) return;
    BK_SEEN(VIM_ROWS_MOVE);
    if (insert->rows_at_end && insert->start_first < insert->block_origin) {
        bk_vim_insert_alone(window); // Vim leaves the others as they were.
        return;
    }
    uint32_t count = 1;
    for (uint32_t index = 1; index < insert->rows_waiting; index += 1) {
        const uint32_t row = bk_vim_place_of(window, places[index] + grown).row;
        const uint32_t end = bk_vim_line_end(window, row);
        const uint32_t columns = bk_vim_columns_at(window, bk_vim_place_of(window, end));
        if (columns < column) continue;
        const uint32_t wanted = insert->rows_at_end ? columns - column : column;
        places[count] = block_place(window, row, wanted) - grown;
        count += 1;
    }
    BK_ASSERT(count <= insert->rows_waiting);
    insert->rows_waiting = count;
    insert->rows_columns = insert->rows_at_end ? 0U : column;
    const uint32_t line = bk_vim_line_start(window, insert->rows_first);
    const bool is_after = insert->rows_indent != BK_VIM_NOWHERE &&
                          insert->start_first > line + insert->rows_indent;
    if (!is_after) insert->rows_indent = BK_VIM_NOWHERE;
    places[0] = insert->start_first;
    if (!insert->rows_at_end) insert->block_origin = insert->start_first; // The cursor ends there.
}

bool bk_vim_insert_rows_end(bk_vim_window *window) {
    bk_vim_insert *insert = &window->insert;
    uint32_t *places = window->vim->block_places;
    if (insert->rows_waiting == 0 || window->vim->block_window != window->id) return true;
    if (insert->rows_moved) block_start_again(window);
    const uint32_t count = insert->rows_waiting;
    if (count == 0) return true;
    BK_ASSERT(insert->block_count == 0);
    BK_ASSERT(count <= window->vim->block_places_max);
    uint32_t grown = 0;
    const bk_vim_text text = block_grown(window, &grown);
    if (text.size == 0) return !window->vim->scratch.is_full;
    bk_vim_edits edits = bk_vim_edits_open(window);
    edits.line = bk_vim_insert_line(window);
    // The rows are as before the insert, so the last one is read again.
    if (edits.line == BK_VIM_EDITS_OF_LAST) insert->has_kept_line = false;
    // The text with the blanks of any row on both sides: each one takes as many of them as it
    // lacks.
    const uint32_t blanks = insert->rows_columns;
    bk_vim_build build = bk_vim_build_open(&window->vim->scratch);
    if (blanks > 0) {
        bk_vim_build_fill(&build, ' ', blanks);
        bk_vim_build_add(&build, text);
        bk_vim_build_fill(&build, ' ', bk_vim_tab_size(window));
    }
    const bk_vim_text filled = blanks > 0 ? bk_vim_build_text(&build) : text;
    if (window->vim->scratch.is_full) return false;
    for (uint32_t row = 1; row < count; row += 1) {
        const uint32_t place = places[row] + grown;
        const block_blanks lacks = block_lacks(window, place);
        bk_vim_edits_add(&edits, place, place + lacks.tab_bytes,
            bk_vim_text_part(filled, blanks - lacks.before, blanks + text.size + lacks.after));
    }
    if (count > 1 && !bk_vim_edits_apply(window, &edits)) return false;
    uint32_t moved = grown;
    for (uint32_t row = 1; row < count; row += 1) {
        const blk_edit *edit = &edits.all[row - 1U];
        const uint32_t before = blanks - (uint32_t)(edit->text - filled.bytes);
        places[row] += moved + before + text.size; // After the text, and before the rest of a tab.
        moved += (uint32_t)(edit->text_bytes - (edit->end - edit->start));
    }
    if (insert->start > places[0]) insert->start = places[0];
    places[0] = window->cursor;
    insert->block_count = count; // They have all the same again, and the marks go up to the last.
    insert->rows_waiting = 0;
    return true;
}

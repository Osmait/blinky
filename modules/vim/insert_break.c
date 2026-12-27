// `'textwidth'`: before a letter that goes past it, the line is broken at the last blanks that fit,
// and as many times as it has to be. A word that is longer than the line stays whole.
#define BLK_UNSTABLE
#include "vim/insert_parts.h"

#include "base/assert.h"

#include "blinky.h"
#include "vim/comments.h"
#include "vim/edits.h"
#include "vim/indents.h"
#include "vim/last_line.h"
#include "vim/lines.h"
#include "vim/near.h"
#include "vim/options.h"
#include "vim/room.h"
#include "vim/scratch.h"
#include "vim/structs.h"

#include <stdbool.h>
#include <stdint.h>

#define LETTER_BYTES 4U

/// The line of the cursor, that is broken into pieces. The places are bytes of the line as it is.
typedef struct break_work {
    bk_vim_window *window;
    bk_vim_place at; // The cursor.
    bk_vim_near line;
    uint32_t tab_size;
    uint32_t from;     // Where the last piece starts,
    uint32_t before;   // how many columns go before it,
    uint32_t least;    // and what is before its first blanks.
    uint32_t letter;   // The columns of the letter that comes.
    bk_vim_text start; // The line break of the last one, and what its line starts with.
    bool is_comment;   // It is in a comment that goes on in each line.
} break_work;

typedef struct break_blanks {
    uint32_t start;
    uint32_t end;
} break_blanks;

/// The blanks where a piece is broken: the last ones that start in the width, or else the first
/// ones after it. False if the piece fits with the letter, or if it has none.
static bool break_find(break_work *work, break_blanks *found) {
    const uint32_t width = work->window->buffer->options.text_width;
    uint32_t place = work->from;
    uint32_t column = work->before;
    bool is_found = false;
    BK_ASSERT(width > 0);
    while (place < work->at.column && (column <= width || !is_found)) {
        const uint32_t start = place;
        while (place < work->at.column && bk_vim_near_is_blank(&work->line, place)) {
            column += bk_vim_near_width(&work->line, place, column, work->tab_size);
            place += 1;
        }
        if (place == start) {
            column += bk_vim_near_width(&work->line, place, column, work->tab_size);
            place = bk_vim_near_after(&work->line, place);
        } else if (start > work->least) {
            *found = (break_blanks){.start = start, .end = place};
            is_found = true;
        }
    }
    // The next letter does not have to look at all of a long word again.
    if (!is_found && work->from == 0) {
        bk_vim_insert *insert = &work->window->insert;
        insert->unbroken_version = work->window->version;
        insert->unbroken_end = work->window->cursor;
        insert->unbroken_least = work->least;
    }
    BK_ASSERT(!is_found || found->start < found->end);
    return is_found && (place < work->at.column || (uint64_t)column + work->letter > width);
}

/// The columns of what a line starts with.
static uint32_t break_columns(bk_vim_text start, uint32_t tab_size) {
    uint32_t columns = 0;
    uint32_t at = 0;
    BK_ASSERT(tab_size > 0);
    while (at < start.size) {
        const uint32_t after = bk_vim_step_after(start, at);
        columns += bk_vim_letter_columns(start, at, after, columns, tab_size);
        at = after;
    }
    BK_ASSERT(at == start.size);
    return columns;
}

/// What the line after a break starts with. All of them have the same, until a comment ends.
static void break_start(break_work *work, uint32_t cut) {
    const bk_vim_window *window = work->window;
    const bk_vim_place place = {.row = work->at.row, .column = cut};
    BK_ASSERT(cut > work->from);
    BK_ASSERT(cut < work->at.column);
    if (work->start.size > 0 &&
        !(work->is_comment && bk_vim_comment_closes(window, place, work->from)))
        return;
    bk_vim_build build = bk_vim_build_open(&window->vim->scratch);
    bk_vim_build_letter(&build, '\n');
    const bk_vim_comment comment = work->is_comment ? bk_vim_comment_next(window, place, &build)
                                                    : BK_VIM_COMMENT_NONE;
    if (comment == BK_VIM_COMMENT_NONE && window->buffer->options.indents) {
        bk_vim_build_add(&build, bk_vim_indent_break(window, place));
    }
    work->is_comment = comment == BK_VIM_COMMENT_GOES_ON;
    work->start = bk_vim_build_text(&build);
    if (work->start.size == 0) return; // There was no room.
    work->before = break_columns(
        bk_vim_text_part(work->start, 1, work->start.size), work->tab_size);
}

/// All the breaks of the line, for the letter that comes.
static void break_all(break_work *work, bk_vim_edits *edits) {
    const bk_vim_window *window = work->window;
    const bool wraps_text = bk_vim_option_formats(window, 't');
    break_blanks blanks = {0};
    BK_ASSERT(edits->count == 0);
    while (work->is_comment || wraps_text) {
        if (!break_find(work, &blanks)) return;
        BK_ASSERT(blanks.end > work->from);
        break_start(work, blanks.start);
        uint32_t end = blanks.end;
        // The ones that are after the cursor do not go to the new line, as with Enter.
        if (end == work->at.column && window->buffer->options.indents) {
            while (bk_vim_near_is_blank(&work->line, end)) end += 1;
        }
        const uint32_t start = work->line.start;
        bk_vim_edits_add(edits, start + blanks.start, start + end, work->start);
        if (window->vim->scratch.is_full) return;
        work->from = blanks.end;
        work->least = blanks.end;
    }
}

/// Whether Replace mode has room for what the breaks take the place of, which are blanks.
static bool break_fits(bk_vim_window *window, const bk_vim_edits *edits) {
    uint32_t bytes = LETTER_BYTES;
    BK_ASSERT(window->mode == BK_VIM_REPLACE);
    BK_ASSERT(edits->count > 0);
    for (uint32_t index = 0; index < edits->count; index += 1) {
        bytes += (uint32_t)(edits->all[index].end - edits->all[index].start);
    }
    if (bk_vim_replaced_fits(&window->insert, edits->count + 1U, bytes)) return true;
    window->vim->scratch.is_full = true;
    return false;
}

static bool break_apply(bk_vim_window *window, const bk_vim_edits *edits) {
    bk_vim_insert *insert = &window->insert;
    const uint32_t first = (uint32_t)edits->all[0].start;
    const uint32_t end = (uint32_t)edits->all[edits->count - 1U].end;
    uint64_t gone = 0;
    uint64_t added = 0;
    BK_ASSERT(edits->count > 0);
    for (uint32_t index = 0; index < edits->count; index += 1) {
        gone += edits->all[index].end - edits->all[index].start;
        added += edits->all[index].text_bytes;
    }
    // With the rows of a block and the letter, which is another edit.
    const uint64_t count = (uint64_t)edits->count + insert->block_count + 1U;
    if (!bk_vim_room_ask(window, count, added + LETTER_BYTES)) return false;
    if (!bk_vim_insert_rows_wait(window, (uint32_t)added)) return false;
    const uint32_t cursor = window->cursor;
    if (window->mode == BK_VIM_REPLACE) {
        if (!break_fits(window, edits) || !bk_vim_edits_fit(window, edits)) return false;
        bk_vim_replaced_here(window);
        // From the last one, so that the places of the others are as they were.
        for (uint32_t index = edits->count; index > 0; index -= 1) {
            const blk_edit *edit = &edits->all[index - 1U];
            bk_vim_replaced_break(
                window, (uint32_t)edit->start, (uint32_t)edit->end, (uint32_t)edit->text_bytes);
        }
    }
    if (!bk_vim_edits_apply(window, edits)) return false;
    bk_vim_last_line_forget(window);
    window->cursor = (uint32_t)((end > cursor ? end : cursor) - gone + added);
    // For Vim the insert started in that line, which ends before that column now.
    if (insert->start > first && insert->start <= cursor) insert->start = first;
    if (insert->start_first > first && insert->start_first <= cursor) insert->start_first = first;
    insert->indent_row = BK_VIM_NOWHERE;
    BK_ASSERT(window->cursor <= bk_vim_size(window));
    return true;
}

bool bk_vim_insert_is_long(const bk_vim_window *window) {
    const uint32_t width = window->buffer->options.text_width;
    BK_ASSERT(window->cursor <= bk_vim_size(window));
    if (width == 0 || !bk_vim_option_formats(window, 'l')) return false;
    const uint32_t row = bk_vim_place_of(window, window->cursor).row;
    const bk_vim_place end = {.row = row, .column = bk_vim_line_size(window, row)};
    BK_ASSERT(row <= bk_vim_row_last(window));
    return bk_vim_columns_at(window, end) > width;
}

bool bk_vim_insert_break(bk_vim_window *window, uint32_t letter) {
    const bk_vim_insert *insert = &window->insert;
    BK_ASSERT(window->change_depth > 0);
    BK_ASSERT(window->cursor <= bk_vim_size(window));
    if (window->buffer->options.text_width == 0 || insert->is_whole) return true;
    if (letter == ' ' || letter == '\t') return true;
    break_work work = {.window = window,
        .at = bk_vim_place_of(window, window->cursor),
        .tab_size = bk_vim_tab_size(window)};
    work.line = bk_vim_near_open(window, work.at.row);
    // A letter that takes the place of another one makes no line longer.
    if (window->mode == BK_VIM_REPLACE && work.at.column < work.line.size) return true;
    if (insert->is_long && bk_vim_place_of(window, insert->start).row == work.at.row &&
        bk_vim_option_formats(window, 'l'))
        return true;
    const uint32_t columns = blk_letter_columns(letter);
    work.letter = letter < 0x20U || letter == 0x7FU ? 2U : columns == 0 ? 1U : columns;
    if (bk_vim_option_formats(window, 'c')) work.least = bk_vim_comment_size(window, work.at);
    work.is_comment = work.least > 0;
    if (insert->unbroken_version == window->version && insert->unbroken_end == window->cursor &&
        insert->unbroken_least <= work.least)
        return true;
    bk_vim_edits edits = bk_vim_edits_open(window);
    edits.are_breaks = true;
    break_all(&work, &edits);
    if (window->vim->scratch.is_full) return false;
    return edits.count == 0 || break_apply(window, &edits);
}

bool bk_vim_insert_letter(bk_vim_window *window, uint32_t letter, bk_vim_text text) {
    bk_vim_insert *insert = &window->insert;
    BK_ASSERT(text.size > 0);
    if (!bk_vim_insert_break(window, letter)) return false;
    const bool is_unbroken = insert->unbroken_version == window->version &&
                             insert->unbroken_end == window->cursor && letter != ' ' &&
                             letter != '\t';
    if (!bk_vim_insert_put(window, text)) return false;
    insert->unbroken_version = is_unbroken ? window->version : 0U;
    insert->unbroken_end = window->cursor;
    BK_ASSERT(window->cursor <= bk_vim_size(window));
    return true;
}

// The keys of Insert mode that change the text around the cursor: Backspace, Enter, Tab, CTRL-W and
// the others.
#define BLK_UNSTABLE
#include "vim/insert_parts.h"

#include "base/assert.h"
#include "base/seen.h"
#include "base/utf8.h"

#include "vim/comments.h"
#include "vim/edits.h"
#include "vim/indents.h"
#include "vim/insert.h"
#include "vim/insert_pairs.h"
#include "vim/kept.h"
#include "vim/key.h"
#include "vim/last_line.h"
#include "vim/letters.h"
#include "vim/lines.h"
#include "vim/near.h"
#include "vim/notation.h"
#include "vim/operators.h"
#include "vim/options.h"
#include "vim/put.h"
#include "vim/room.h"
#include "vim/scratch.h"
#include "vim/structs.h"
#include "vim/typeahead.h"

#include <stdbool.h>
#include <stddef.h>
#include <stdint.h>

void bk_vim_insert_alone(bk_vim_window *window) {
    struct blk_vim *vim = window->vim;
    BK_ASSERT(window->id > 0);
    BK_ASSERT(window->insert.block_count <= vim->block_places_max);
    window->insert.block_count = 0;
    window->insert.rows_waiting = 0;
    if (vim->block_window == window->id) vim->block_window = 0;
}

/// Changes a range where only one cursor writes, and leaves the cursor in a place of the new text.
static bool insert_edits_one(
    bk_vim_window *window, uint32_t start, uint32_t end, bk_vim_text text, uint32_t cursor) {
    BK_ASSERT(start <= end);
    BK_ASSERT(cursor <= bk_vim_size(window) + text.size);
    if (!bk_vim_insert_rows_wait(window, text.size)) return false;
    if (!bk_vim_change(window, start, end, text)) return false;
    bk_vim_replaced_move(&window->insert, start, end, text.size);
    window->cursor = cursor;
    return true;
}

/// In a block, `text` takes the place of the same bytes before the cursor of each row, but not past
/// the start of its line.
static bool insert_edits_rows_back(bk_vim_window *window, uint32_t bytes, bk_vim_text text) {
    uint32_t *places = window->vim->block_places;
    const uint32_t count = window->insert.block_count;
    BK_ASSERT(count <= window->vim->block_places_max);
    bk_vim_edits edits = bk_vim_edits_open(window);
    edits.line = bk_vim_insert_line(window);
    uint32_t gone = 0;
    for (uint32_t row = 0; row < count; row += 1) {
        const bk_vim_place at = bk_vim_place_of(window, places[row]);
        bk_vim_near line = bk_vim_near_open(window, at.row);
        const uint32_t column = bk_vim_near_start(
            &line, at.column > bytes ? at.column - bytes : 0U);
        const uint32_t size = at.column - column;
        if (size > 0 || text.size > 0) {
            bk_vim_edits_add(&edits, places[row] - size, places[row], text);
        }
    }
    if (!bk_vim_edits_apply(window, &edits)) return false;
    // Only now, for what has no room is done again from the same places.
    uint32_t edit = 0;
    uint32_t added = 0;
    for (uint32_t row = 0; row < count; row += 1) {
        if (edit < edits.count && edits.all[edit].end == places[row]) {
            gone += (uint32_t)(edits.all[edit].end - edits.all[edit].start);
            added += text.size;
            edit += 1;
        }
        places[row] = places[row] - gone + added;
    }
    BK_ASSERT(edit == edits.count);
    BK_ASSERT(window->insert.block_main < count);
    window->cursor = places[window->insert.block_main];
    return true;
}

/// `text` takes the place of what goes from `start` up to the cursor, and the cursor goes after it.
static bool insert_edits_before(bk_vim_window *window, uint32_t start, bk_vim_text text) {
    BK_ASSERT(start <= window->cursor);
    bk_vim_insert *insert = &window->insert;
    const bool is_in_line = bk_vim_place_of(window, start).row ==
                            bk_vim_place_of(window, window->cursor).row;
    BK_ASSERT(window->change_depth > 0);
    // Before where the insert started, only the first row loses letters.
    if (insert->block_count > 0 && is_in_line && start >= insert->start_first) {
        return insert_edits_rows_back(window, window->cursor - start, text);
    }
    return insert_edits_one(window, start, window->cursor, text, start + text.size);
}

/// Deletes from a place up to the cursor.
static bool insert_edits_back(bk_vim_window *window, uint32_t start) {
    BK_ASSERT(start <= window->cursor);
    BK_ASSERT(window->change_depth > 0);
    return insert_edits_before(window, start, (bk_vim_text){0});
}

/// In Replace mode, what the last letter took away comes back.
static bool insert_edits_give_back(bk_vim_window *window) {
    BK_ASSERT(window->mode == BK_VIM_REPLACE);
    BK_ASSERT(window->cursor > 0);
    const bk_vim_place at = bk_vim_place_of(window, window->cursor);
    const uint32_t before = bk_vim_letter_before(window, at);
    BK_ASSERT(at.column > 0);
    return bk_vim_replaced_back(window, window->cursor - (at.column - before));
}

/// The same up to `start`, and then some spaces that take the place of nothing.
static bool insert_edits_give_back_to(bk_vim_window *window, uint32_t start, uint32_t spaces) {
    BK_ASSERT(window->mode == BK_VIM_REPLACE);
    BK_ASSERT(start < window->cursor);
    if (spaces == 0) return bk_vim_replaced_back(window, start);
    if (!bk_vim_replaced_fits(&window->insert, spaces, 0)) window->vim->scratch.is_full = true;
    if (window->vim->scratch.is_full || !bk_vim_room_ask(window, 2, spaces)) return false;
    if (!bk_vim_replaced_back(window, start)) return false;
    bk_vim_build build = bk_vim_build_open(&window->vim->scratch);
    bk_vim_build_fill(&build, ' ', spaces);
    const bk_vim_text text = bk_vim_build_text(&build);
    if (!bk_vim_change(window, window->cursor, window->cursor, text)) return false;
    bk_vim_replaced_add_blanks(window, spaces);
    return true;
}

/// The step of Tab and Backspace, or zero for a tab as it is and for one letter. `*is_indent` says
/// that it is the one of `'smarttab'` for the indentation.
static uint32_t insert_edits_step(const bk_vim_window *window, bk_vim_place at, bool *is_indent) {
    const int32_t size = window->buffer->options.soft_tab;
    const uint32_t width = bk_vim_shift_width(window);
    BK_ASSERT(size <= UINT16_MAX);
    BK_ASSERT(width > 0);
    *is_indent = window->vim->options.smart_tab && bk_vim_first_letter(window, at.row) >= at.column;
    if (*is_indent) return width;
    return size < 0 ? width : (uint32_t)size;
}

/// `'softtabstop'` and `'smarttab'`: Backspace goes to the stop before, and writes spaces if a tab
/// was wider.
static bool insert_edits_soft_back(bk_vim_window *window, bk_vim_place at, uint32_t soft) {
    BK_SEEN(VIM_SOFT_BACK);
    bk_vim_near line = bk_vim_near_open(window, at.row);
    const uint32_t tab_size = bk_vim_tab_size(window);
    BK_ASSERT(soft > 0);
    BK_ASSERT(at.column > 0);
    BK_ASSERT(at.column <= line.size);
    const uint32_t start = bk_vim_near_columns(&line, at.column, tab_size);
    const uint32_t wanted = (start - 1U) / soft * soft;
    uint32_t to = at.column;
    uint32_t columns = start;
    while (columns > wanted && to > 0 && bk_vim_near_is_blank(&line, to - 1U)) {
        to -= 1;
        columns = bk_vim_near_columns(&line, to, tab_size);
    }
    uint32_t spaces = wanted > columns ? wanted - columns : 0U;
    if (columns + spaces >= start && to > 0) { // It would stay where it was.
        to = bk_vim_near_before(&line, to);
        spaces = 0;
    }
    const uint32_t line_start = window->cursor - at.column;
    if (window->mode == BK_VIM_REPLACE) {
        return insert_edits_give_back_to(window, line_start + to, spaces);
    }
    bk_vim_build build = bk_vim_build_open(&window->vim->scratch);
    bk_vim_build_fill(&build, ' ', spaces);
    return insert_edits_before(window, line_start + to, bk_vim_build_text(&build));
}

/// Joins the line with the one before it. In Replace mode it only goes there if nobody typed Enter.
/// An insert that started in this one starts now there.
static bool insert_edits_join(bk_vim_window *window, uint32_t row) {
    BK_ASSERT(row > 0);
    BK_ASSERT(window->cursor == bk_vim_line_start(window, row));
    bk_vim_insert *insert = &window->insert;
    const uint32_t start = bk_vim_line_end(window, row - 1U);
    if (bk_vim_place_of(window, insert->start).row == row) insert->start = start;
    if (bk_vim_place_of(window, insert->start_first).row == row) insert->start_first = start;
    const bool is_block = insert->kind == BK_VIM_INSERT_BLOCK ||
                          insert->kind == BK_VIM_INSERT_BLOCK_END;
    if (is_block && bk_vim_place_of(window, insert->block_origin).row == row) {
        insert->has_left_block = true;
    }
    if (window->mode == BK_VIM_REPLACE) return bk_vim_replaced_back(window, start);
    return insert_edits_back(window, start);
}

static bool insert_edits_backspace(bk_vim_window *window) {
    const bk_vim_place at = bk_vim_place_of(window, window->cursor);
    BK_ASSERT(window->cursor > 0);
    if (at.column == 0) return insert_edits_join(window, at.row);
    bool is_pair = false;
    if (!bk_vim_pair_delete(window, &is_pair)) return false;
    if (is_pair) return true;
    bk_vim_near line = bk_vim_near_open(window, at.row);
    BK_ASSERT(at.column <= line.size);
    bool is_indent = false;
    const uint32_t soft = insert_edits_step(window, at, &is_indent);
    if (soft > 0 && bk_vim_near_is_blank(&line, at.column - 1U)) {
        const bool is_space = bk_vim_near_byte(&line, at.column - 1U) == ' ';
        if (is_indent || !is_space || !window->insert.has_space) {
            window->insert.has_space = false;
            return insert_edits_soft_back(window, at, soft);
        }
    }
    if (window->mode == BK_VIM_REPLACE) return insert_edits_give_back(window);
    return insert_edits_back(
        window, window->cursor - at.column + bk_vim_near_before(&line, at.column));
}

static bool insert_edits_delete(bk_vim_window *window) {
    BK_ASSERT(window->change_depth > 0);
    window->insert.indent_row = BK_VIM_NOWHERE;
    if (window->cursor >= bk_vim_size(window)) return true;
    const bk_vim_place at = bk_vim_place_of(window, window->cursor);
    const uint32_t size = bk_vim_line_size(window, at.row);
    BK_ASSERT(at.column <= size);
    const uint32_t end = at.column >= size
                             ? bk_vim_line_next(window, at.row)
                             : window->cursor - at.column + bk_vim_letter_after(window, at);
    return insert_edits_one(window, window->cursor, end, (bk_vim_text){0}, window->cursor);
}

bk_vim_text bk_vim_insert_indent(const bk_vim_window *window, bk_vim_place place) {
    BK_ASSERT(window->buffer != NULL);
    uint32_t blanks = bk_vim_first_letter(window, place.row);
    if (blanks > place.column) blanks = place.column;
    if (blanks == 0) return (bk_vim_text){0};
    bk_vim_build build = bk_vim_build_open(&window->vim->scratch);
    const uint32_t columns = bk_vim_columns_at(
        window, (bk_vim_place){.row = place.row, .column = blanks});
    bk_vim_indent_write(window, &build, columns);
    BK_ASSERT(columns >= blanks);
    return bk_vim_build_text(&build);
}

/// Enter and Tab in Replace mode. The first letter takes the place of what goes from `start`, where
/// blanks that were typed may start, up to `end`, and the blanks after it of nothing. Backspace
/// goes over them one by one, and then gives back what was there before all.
static bool insert_edits_over(
    bk_vim_window *window, uint32_t start, uint32_t end, bk_vim_text text) {
    const uint32_t typed = window->cursor - start;
    const bk_vim_text old = bk_vim_copy(window, window->cursor, end);
    BK_ASSERT(window->mode == BK_VIM_REPLACE);
    BK_ASSERT(text.size > 0 || window->vim->scratch.is_full);
    if (!bk_vim_replaced_fits(&window->insert, text.size, old.size)) {
        window->vim->scratch.is_full = true;
    }
    if (window->vim->scratch.is_full) return false;
    if (!bk_vim_change(window, start, end, text)) return false;
    window->cursor = start + 1U;
    bk_vim_replaced_add_over(window, typed, old);
    for (uint32_t at = 1; at < text.size;) { // Also the sign of a comment, letter by letter.
        const uint32_t size = bk_utf8_letter_bytes(text.bytes + at, text.size - at);
        window->cursor += size;
        bk_vim_replaced_add(window, size, (bk_vim_text){0});
        at += size;
    }
    BK_ASSERT(window->cursor == start + text.size);
    BK_ASSERT(window->insert.replaced_end == window->cursor);
    return true;
}

static bool insert_edits_enter(bk_vim_window *window) {
    bk_vim_insert *insert = &window->insert;
    const bk_vim_place at = bk_vim_place_of(window, window->cursor);
    bk_vim_near line = bk_vim_near_open(window, at.row);
    BK_ASSERT(at.column <= line.size);
    const bool indents = window->buffer->options.indents;
    bk_vim_build build = bk_vim_build_open(&window->vim->scratch);
    bk_vim_build_letter(&build, '\n');
    // What `^` CTRL-D took away comes back, but in a line that has another indentation.
    const bool comes_back = insert->indent_next != BK_VIM_NOWHERE &&
                            (at.column == 0 || bk_vim_near_blanks(&line) == 0);
    const bool may_go_on = !comes_back && !insert->is_whole && bk_vim_option_formats(window, 'r');
    const bk_vim_comment comment = may_go_on ? bk_vim_comment_next(window, at, &build)
                                             : BK_VIM_COMMENT_NONE;
    const bool is_plain = comment == BK_VIM_COMMENT_NONE;
    const uint32_t after = comes_back || !is_plain ? 0U : bk_vim_pair_break(window, at, &build);
    if (indents && comes_back) {
        bk_vim_indent_write(window, &build, insert->indent_next);
    } else if (indents && is_plain && after == 0) {
        bk_vim_build_add(&build, bk_vim_indent_break(window, at));
    }
    insert->indent_next = BK_VIM_NOWHERE;
    const bk_vim_text text = bk_vim_build_text(&build);
    uint32_t start = window->cursor;
    uint32_t end = window->cursor;
    // The blanks that are after the cursor do not go to the new line.
    while (indents && bk_vim_near_is_blank(&line, at.column + (end - window->cursor))) end += 1;
    // The blanks that nobody typed after do not stay, also with letters after the cursor. After the
    // sign of a comment they are the last ones.
    if (insert->indent_row == at.row) {
        uint32_t column = at.column;
        while (column > 0 && bk_vim_near_is_blank(&line, column - 1U)) column -= 1;
        start -= at.column - column;
        if (insert->start > start) insert->start = start;
        if (insert->start_first > start) insert->start_first = start;
    }
    insert->indent_row = indents || !is_plain ? at.row + 1U : BK_VIM_NOWHERE;
    BK_ASSERT(start <= window->cursor);
    BK_ASSERT(window->cursor <= end);
    if (window->mode == BK_VIM_REPLACE) return insert_edits_over(window, start, end, text);
    return insert_edits_one(window, start, end, text, start + text.size - after);
}

/// Where the blanks before the cursor change, for them and a Tab to go up to the column `target`
/// with as many tabs as they can: from their first space, if a tab fits there. In Replace mode and
/// in a block the ones from before the insert stay. `*columns` is of that place.
static uint32_t insert_edits_tabs_from(
    const bk_vim_window *window, bk_vim_place at, uint32_t target, uint32_t *columns) {
    bk_vim_near line = bk_vim_near_open(window, at.row);
    const uint32_t tab_size = bk_vim_tab_size(window);
    const bk_vim_place first = bk_vim_place_of(window, window->insert.start);
    const bool has_stop = window->mode == BK_VIM_REPLACE || window->insert.block_count > 0;
    const uint32_t stop = has_stop && first.row == at.row ? first.column : 0U;
    uint32_t from = at.column;
    BK_ASSERT(at.column <= line.size);
    while (from > stop && bk_vim_near_is_blank(&line, from - 1U)) from -= 1;
    *columns = bk_vim_near_columns(&line, from, tab_size);
    while (from < at.column && bk_vim_near_byte(&line, from) == '\t') {
        *columns += tab_size - (*columns % tab_size);
        from += 1;
    }
    if (*columns + tab_size - (*columns % tab_size) <= target) return from;
    *columns = bk_vim_near_columns(&line, at.column, tab_size);
    BK_ASSERT(*columns < target);
    return at.column;
}

/// The blanks from a column up to another one.
static bk_vim_text insert_edits_blanks(
    const bk_vim_window *window, uint32_t columns, uint32_t target, bool expands) {
    const uint32_t tab_size = bk_vim_tab_size(window);
    uint32_t left = target - columns;
    BK_ASSERT(columns < target);
    BK_ASSERT(tab_size > 0);
    bk_vim_build build = bk_vim_build_open(&window->vim->scratch);
    if (!expands && target / tab_size > columns / tab_size) {
        bk_vim_build_fill(&build, '\t', (target / tab_size) - (columns / tab_size));
        left = target % tab_size;
    }
    bk_vim_build_fill(&build, ' ', left);
    return bk_vim_build_text(&build);
}

static bool insert_edits_tab(bk_vim_window *window) {
    const bk_vim_place at = bk_vim_place_of(window, window->cursor);
    bool is_indent = false;
    const uint32_t soft = insert_edits_step(window, at, &is_indent);
    const uint32_t tab_size = bk_vim_tab_size(window);
    const bool expands = window->buffer->options.expands_tab;
    // A step that is a tab, and that is not of `'softtabstop'`, does not take the spaces before it.
    const bool is_tab = soft == 0 || (soft == tab_size && window->buffer->options.soft_tab == 0);
    if (!expands && is_tab) return bk_vim_insert_put(window, BK_VIM_TEXT("\t"));
    bk_vim_near line = bk_vim_near_open(window, at.row);
    uint32_t columns = bk_vim_near_columns(&line, at.column, tab_size);
    const uint32_t step = soft > 0 ? soft : tab_size;
    const uint32_t target = columns + step - (columns % step);
    const uint32_t from = expands ? at.column
                                  : insert_edits_tabs_from(window, at, target, &columns);
    const bk_vim_text blanks = insert_edits_blanks(window, columns, target, expands);
    const uint32_t start = window->cursor - (at.column - from);
    BK_ASSERT(target > columns);
    BK_ASSERT(from <= at.column);
    if (window->mode != BK_VIM_REPLACE) {
        if (from == at.column) return bk_vim_insert_put(window, blanks);
        window->insert.indent_row = BK_VIM_NOWHERE;
        return insert_edits_before(window, start, blanks);
    }
    const uint32_t after = at.column < line.size ? bk_vim_near_after(&line, at.column) : line.size;
    window->insert.indent_row = BK_VIM_NOWHERE;
    return insert_edits_over(window, start, window->cursor + (after - at.column), blanks);
}

/// Where the word before a column starts, or where the insert did, once.
static uint32_t insert_edits_word(const bk_vim_window *window, bk_vim_place at, uint32_t stop) {
    bk_vim_near line = bk_vim_near_open(window, at.row);
    const bk_vim_keywords *keywords = &window->buffer->options.keywords;
    uint32_t to = at.column;
    BK_ASSERT(to <= line.size);
    while (to > 0 && to != stop) {
        const uint32_t before = bk_vim_near_before(&line, to);
        if (!bk_vim_near_is_blank(&line, before)) break; // With a mark over it, it is one too.
        to = before;
    }
    if (to == stop || to == 0) return to;
    const uint32_t kind = bk_vim_letter_kind(
        keywords, bk_vim_near_letter(&line, bk_vim_near_before(&line, to)), false);
    while (to > 0 && to != stop) {
        const uint32_t before = bk_vim_near_before(&line, to);
        if (bk_vim_letter_kind(keywords, bk_vim_near_letter(&line, before), false) != kind) break;
        to = before;
    }
    BK_ASSERT(to < at.column);
    return to;
}

static bool insert_edits_delete_to(bk_vim_window *window, uint32_t start) {
    BK_ASSERT(start <= window->cursor);
    BK_ASSERT(window->change_depth > 0);
    // Where the insert started stays in its column, and it stops there again.
    if (window->mode == BK_VIM_REPLACE) return bk_vim_replaced_back(window, start);
    return insert_edits_back(window, start);
}

/// The column where CTRL-W and CTRL-U stop, or BK_VIM_NOWHERE. Letters of other sizes may have it
/// in the middle of one, and then they do not stop, as in Vim.
static uint32_t insert_edits_stop(const bk_vim_window *window, bk_vim_place at) {
    const uint32_t start = window->insert.start_first;
    const bk_vim_place first = bk_vim_place_of(window, start);
    BK_ASSERT(window->cursor >= at.column);
    BK_ASSERT(at.column > 0);
    if (first.row != at.row || first.column >= at.column) return BK_VIM_NOWHERE;
    return window->cursor - at.column + first.column == start ? first.column : BK_VIM_NOWHERE;
}

static bool insert_edits_word_back(bk_vim_window *window) {
    BK_ASSERT(window->cursor > 0);
    const bk_vim_place at = bk_vim_place_of(window, window->cursor);
    if (at.column == 0) return insert_edits_join(window, at.row);
    const uint32_t to = insert_edits_word(window, at, insert_edits_stop(window, at));
    BK_ASSERT(to < at.column);
    return insert_edits_delete_to(window, window->cursor - (at.column - to));
}

static bool insert_edits_line_back(bk_vim_window *window) {
    BK_ASSERT(window->cursor > 0);
    const bk_vim_place at = bk_vim_place_of(window, window->cursor);
    if (at.column == 0) return insert_edits_join(window, at.row);
    uint32_t to = 0;
    if (window->buffer->options.indents) {
        const uint32_t first = bk_vim_first_letter(window, at.row);
        if (first < at.column) to = first;
    }
    const uint32_t stop = insert_edits_stop(window, at);
    if (stop != BK_VIM_NOWHERE && stop > to) to = stop;
    BK_ASSERT(to < at.column);
    return insert_edits_delete_to(window, window->cursor - (at.column - to));
}

/// An indentation of some columns, and spaces inside of it for the cursor to be `before` columns
/// from its end. `*column` is where the cursor is then.
static bk_vim_text insert_edits_indent_text(
    const bk_vim_window *window, uint32_t columns, uint32_t before, uint32_t *column) {
    const uint32_t tab_size = bk_vim_tab_size(window);
    const uint32_t wanted = columns > before ? columns - before : 0U;
    bk_vim_build plain = bk_vim_build_open(&window->vim->scratch);
    bk_vim_indent_write(window, &plain, columns);
    const bk_vim_text indent = bk_vim_build_text(&plain);
    uint32_t reached = 0;
    uint32_t at = 0;
    while (at < indent.size) {
        const bool is_tab = indent.bytes[at] == '\t';
        const uint32_t next = reached + (is_tab ? tab_size - (reached % tab_size) : 1U);
        if (next > wanted) break;
        reached = next;
        at += 1;
    }
    BK_ASSERT(reached <= wanted || window->vim->scratch.is_full);
    *column = at + (wanted > reached ? wanted - reached : 0U);
    bk_vim_build build = bk_vim_build_open(&window->vim->scratch);
    bk_vim_build_add(&build, bk_vim_text_part(indent, 0, at));
    bk_vim_build_fill(&build, ' ', *column - at);
    bk_vim_build_add(&build, bk_vim_text_part(indent, at, indent.size));
    return bk_vim_build_text(&build);
}

/// Where an insert started in a line, after its indentation of `old` bytes has `now`. With the
/// cursor in the indentation, all of it is of who types.
static void insert_edits_start(
    uint32_t *start, uint32_t line_start, uint32_t old, uint32_t now, bool is_in_text) {
    BK_ASSERT(*start >= line_start);
    const uint32_t moved = *start + now;
    *start = is_in_text && moved > line_start + old ? moved - old : line_start;
    BK_ASSERT(*start >= line_start);
}

/// Writes the indentation of the line. The cursor goes with the letters after it, and if it was in
/// the indentation it stays at the same distance of them.
static bool insert_edits_indent(bk_vim_window *window, uint32_t columns) {
    bk_vim_insert *insert = &window->insert;
    const bk_vim_place at = bk_vim_place_of(window, window->cursor);
    const uint32_t old = bk_vim_first_letter(window, at.row);
    const uint32_t start = window->cursor - at.column;
    const uint32_t end = bk_vim_line_end(window, at.row);
    const bool is_in_text = at.column > old;
    uint32_t before = 0;
    if (at.column < old) before = bk_vim_indent_in(window, at.row) - bk_vim_columns_at(window, at);
    uint32_t column = 0;
    const bk_vim_text indent = insert_edits_indent_text(window, columns, before, &column);
    if (at.column >= old) column = at.column - old + indent.size;
    // Of a line without letters, nobody typed it yet.
    if (start + old < end) insert->indent_row = BK_VIM_NOWHERE;
    BK_ASSERT(start + old <= end);
    const bool replaces = window->mode == BK_VIM_REPLACE && !is_in_text;
    if (replaces) {
        if (!bk_vim_replaced_fits(insert, column, 0)) window->vim->scratch.is_full = true;
        if (!bk_vim_change(window, start, start + old, indent)) return false;
        bk_vim_replaced_blanks_are(window, start + column);
    } else if (!insert_edits_one(window, start, start + old, indent, start + column)) {
        return false;
    }
    uint32_t *const starts[] = {&insert->start, &insert->start_typed, &insert->start_first};
    for (uint32_t index = 0; index < sizeof(starts) / sizeof(starts[0]); index += 1) {
        if (*starts[index] < start || *starts[index] > end) continue;
        insert_edits_start(starts[index], start, old, indent.size, is_in_text);
    }
    return true;
}

/// `0` CTRL-D and `^` CTRL-D: the letter goes, and so does all the indentation. After `^` the next
/// line has it again.
static bool insert_edits_no_indent(bk_vim_window *window, bool comes_back) {
    BK_ASSERT(window->cursor > 0);
    BK_ASSERT(window->change_depth > 0);
    if (!bk_vim_room_ask(window, 2, 0)) return false;
    const bool is_over = window->mode == BK_VIM_REPLACE;
    if (!(is_over ? insert_edits_give_back(window)
                  : insert_edits_back(window, window->cursor - 1U)))
        return false;
    const uint32_t row = bk_vim_place_of(window, window->cursor).row;
    if (comes_back) window->insert.indent_next = bk_vim_indent_in(window, row);
    return insert_edits_indent(window, 0);
}

/// CTRL-T and CTRL-D: the indentation goes to the next stop, and the cursor stays in its letter.
static bool insert_edits_shift(bk_vim_window *window, bool is_left) {
    const bk_vim_place at = bk_vim_place_of(window, window->cursor);
    const uint32_t width = bk_vim_shift_width(window);
    const uint32_t last = window->insert.key_before;
    BK_ASSERT(width > 0);
    if (is_left && (last == '0' || last == '^') && at.column > 0) {
        const bk_vim_place before = {.row = at.row, .column = bk_vim_letter_before(window, at)};
        if (bk_vim_letter_at(window, before) == last) {
            return insert_edits_no_indent(window, last == '^');
        }
    }
    const uint32_t columns = bk_vim_indent_in(window, at.row);
    uint32_t steps = columns / width;
    if (!is_left) {
        steps += 1;
    } else if (columns % width == 0 && steps > 0) {
        steps -= 1;
    }
    return insert_edits_indent(window, steps * width);
}

/// How many columns before one of them have what a block has typed in the line below, which for Vim
/// is not there yet.
static uint32_t insert_edits_typed_below(
    const bk_vim_window *window, bk_vim_near *line, uint32_t columns) {
    const bk_vim_insert *insert = &window->insert;
    const uint32_t end = insert->block_count > 1 ? window->vim->block_places[1] : 0U;
    if (end < line->start || end > line->start + line->size) return 0;
    BK_ASSERT(insert->block_main == 0);
    BK_ASSERT(insert->start_first <= window->cursor);
    const uint32_t tab_size = bk_vim_tab_size(window);
    const uint32_t start = end - (window->cursor - insert->start_first);
    const uint32_t before = bk_vim_near_columns(line, start - line->start, tab_size);
    if (columns < before) return 0;
    return bk_vim_near_columns(line, end - line->start, tab_size) - before;
}

/// CTRL-E and CTRL-Y: the letter that is under the cursor, or over it.
static bool insert_edits_copy(bk_vim_window *window, bool is_below) {
    const bk_vim_place at = bk_vim_place_of(window, window->cursor);
    if (is_below ? at.row == bk_vim_row_last(window) : at.row == 0) return true;
    bk_vim_near line = bk_vim_near_open(window, is_below ? at.row + 1U : at.row - 1U);
    const uint32_t tab_size = bk_vim_tab_size(window);
    uint32_t columns = bk_vim_columns_at(window, at);
    if (is_below) columns += insert_edits_typed_below(window, &line, columns);
    const uint32_t from = bk_vim_near_at_column(&line, columns, tab_size, true);
    if (from >= line.size) return true;
    const uint32_t letter = bk_vim_near_letter(&line, from);
    // As if it was typed after CTRL-V. The ones that are no key of one byte are as they are.
    if (letter < 256U && !bk_vim_is_alpha(letter) && !bk_vim_is_digit(letter)) {
        bk_vim_insert_record(window, BK_VIM_CTRL('v'));
    }
    bk_vim_insert_record_letter(window, letter);
    const bk_vim_text text = bk_vim_copy(
        window, line.start + from, line.start + bk_vim_near_after(&line, from));
    BK_ASSERT(text.size > 0 || window->vim->scratch.is_full);
    BK_ASSERT(at.column <= bk_vim_line_size(window, at.row));
    return !window->vim->scratch.is_full && bk_vim_insert_put(window, text);
}

/// CTRL-A: what was inserted the last time.
static bool insert_edits_again(bk_vim_window *window) {
    struct blk_vim *vim = window->vim;
    BK_ASSERT(vim->insert_last.size <= vim->insert_last.room);
    if (!vim->has_insert_last) return bk_vim_put_untyped(window);
    bk_vim_keys keys = bk_vim_keys_open(&vim->scratch);
    bk_vim_raw_read(bk_vim_kept_text(&vim->insert_last), &keys);
    BK_ASSERT(keys.count <= vim->insert_last.size);
    return bk_vim_stuff(vim, keys.all, keys.count, false);
}

/// After Backspace, CTRL-W and CTRL-U. Who deletes an indentation did type in that line.
static bool insert_edits_gone_back(bk_vim_window *window, bool is_done) {
    if (!is_done) return false;
    const uint32_t column = bk_vim_place_of(window, window->cursor).column;
    BK_ASSERT(column <= window->cursor);
    if (column <= 1U) window->insert.indent_row = BK_VIM_NOWHERE;
    if (window->insert.is_first_kept && window->cursor < window->insert.start_first) {
        window->insert.start_first = window->cursor;
    }
    BK_ASSERT(window->change_depth > 0);
    return true;
}

/// The keys that a terminal may send in two ways.
static uint32_t insert_edits_same_key(uint32_t key) {
    BK_ASSERT(key != BK_VIM_NOWHERE);
    BK_ASSERT(BK_VIM_KEY_LAST <= BK_VIM_CODE_MASK);
    if (key == BK_VIM_CTRL('h')) return BK_VIM_KEY_BACKSPACE;
    if (key == BK_VIM_CTRL('m') || key == BK_VIM_CTRL('j')) return BK_VIM_KEY_ENTER;
    if (key == BK_VIM_CTRL('i')) return BK_VIM_KEY_TAB;
    return key == BK_VIM_CTRL('q') ? BK_VIM_CTRL('v') : key;
}

/// The keys that are recorded before they do anything.
static bool insert_edits_do(bk_vim_window *window, uint32_t key) {
    BK_ASSERT(window->change_depth > 0);
    const bool is_indent = key == BK_VIM_CTRL('t') || key == BK_VIM_CTRL('d');
    if (key == BK_VIM_KEY_TAB || key == BK_VIM_KEY_ENTER || is_indent) {
        window->insert.has_space = false;
    }
    switch (key) {
    case BK_VIM_KEY_DELETE:
        return insert_edits_delete(window);
    case BK_VIM_KEY_ENTER:
        if (!insert_edits_enter(window)) return false;
        bk_vim_last_line_forget(window);
        return true;
    case BK_VIM_KEY_TAB:
        return insert_edits_tab(window);
    case BK_VIM_CTRL('w'):
        return insert_edits_gone_back(window, insert_edits_word_back(window));
    case BK_VIM_CTRL('u'):
        return insert_edits_gone_back(window, insert_edits_line_back(window));
    case BK_VIM_CTRL('t'):
        return insert_edits_shift(window, false);
    case BK_VIM_CTRL('d'):
        return insert_edits_shift(window, true);
    case BK_VIM_KEY_INSERT:
        if (!bk_vim_insert_rows_wait(window, 0)) return false;
        window->mode = window->mode == BK_VIM_INSERT ? BK_VIM_REPLACE : BK_VIM_INSERT;
        return true;
    default:
        break;
    }
    BK_ASSERT(key == BK_VIM_CTRL('v'));
    bk_vim_literal_open(&window->insert);
    return true;
}

static bool insert_edits_is_do(uint32_t key) {
    static const uint32_t keys[] = {BK_VIM_KEY_DELETE, BK_VIM_KEY_ENTER, BK_VIM_KEY_TAB,
        BK_VIM_KEY_INSERT, BK_VIM_CTRL('w'), BK_VIM_CTRL('u'), BK_VIM_CTRL('t'), BK_VIM_CTRL('d'),
        BK_VIM_CTRL('v')};
    BK_ASSERT(key != BK_VIM_NOWHERE);
    bool is_found = false;
    for (uint32_t index = 0; index < sizeof(keys) / sizeof(keys[0]); index += 1) {
        is_found = is_found || keys[index] == key;
    }
    BK_ASSERT(!is_found || !bk_vim_key_is_letter(key));
    return is_found;
}

/// A letter, and with it the indentation of its line, if it closes a bracket.
static bool insert_edits_letter(bk_vim_window *window, uint32_t letter) {
    BK_ASSERT(bk_vim_key_is_letter(letter));
    BK_ASSERT(window->change_depth > 0);
    uint8_t bytes[4];
    const bk_vim_text text = {.bytes = bytes, .size = bk_utf8_write(letter, bytes)};
    bool is_pair = false;
    if (!bk_vim_pair_type(window, text, &is_pair)) return false;
    if (is_pair) return true;
    const bool is_plain = window->mode == BK_VIM_INSERT && window->insert.block_count == 0;
    const bk_vim_place at = bk_vim_place_of(window, window->cursor);
    if (is_plain && letter == '/' && window->insert.indent_row == at.row) {
        const uint32_t star = bk_vim_comment_star(window, at); // It was put by the line before.
        if (star > 0) {
            window->insert.indent_row = BK_VIM_NOWHERE;
            return insert_edits_before(window, window->cursor - at.column + star, text);
        }
    }
    uint32_t columns = 0;
    if (!is_plain || !bk_vim_indent_closes(window, letter, &columns)) {
        return bk_vim_insert_letter(window, letter, text);
    }
    const uint32_t start = window->cursor - at.column;
    bk_vim_build build = bk_vim_build_open(&window->vim->scratch);
    bk_vim_indent_write(window, &build, columns);
    bk_vim_build_add(&build, text);
    const bk_vim_text whole = bk_vim_build_text(&build);
    window->insert.indent_row = BK_VIM_NOWHERE;
    return insert_edits_one(window, start, window->cursor, whole, start + whole.size);
}

bool bk_vim_insert_is_idle(const bk_vim_window *window, uint32_t typed) {
    const uint32_t key = insert_edits_same_key(typed);
    BK_ASSERT(window->cursor <= bk_vim_size(window));
    BK_ASSERT(window->change_depth > 0);
    const bool is_back = key == BK_VIM_KEY_BACKSPACE || key == BK_VIM_CTRL('w') ||
                         key == BK_VIM_CTRL('u');
    return is_back && window->cursor == 0;
}

static bool insert_edits_act(bk_vim_window *window, uint32_t typed, bool *is_known) {
    BK_ASSERT(!window->insert.is_literal);
    BK_ASSERT(window->insert.paste == BK_VIM_PASTE_NONE);
    *is_known = true;
    window->insert.key_before = window->insert.key_last;
    window->insert.key_last = typed;
    if (bk_vim_key_is_letter(typed)) {
        bk_vim_insert_record(window, typed);
        if (typed == ' ') window->insert.has_space = true;
        return insert_edits_letter(window, typed);
    }
    const uint32_t key = insert_edits_same_key(typed);
    if (bk_vim_insert_is_idle(window, typed)) return true; // It is not recorded either.
    if (insert_edits_is_do(key)) {
        const bool had_changed = window->insert.has_changed;
        // CTRL-V is recorded with its letter: a text of the app may come before that one.
        if (key != BK_VIM_CTRL('v')) bk_vim_insert_record(window, typed);
        window->insert.has_changed = true;
        if (key == BK_VIM_KEY_INSERT) window->insert.has_changed = had_changed;
        return insert_edits_do(window, key);
    }
    if (key == BK_VIM_KEY_BACKSPACE) {
        bk_vim_insert_record(window, typed);
        return insert_edits_gone_back(window, insert_edits_backspace(window));
    }
    if (key == BK_VIM_CTRL('r')) {
        window->insert.paste = BK_VIM_PASTE_NAME;
        return true;
    }
    if (key == BK_VIM_CTRL('a')) return insert_edits_again(window);
    if (key == BK_VIM_CTRL('e') || key == BK_VIM_CTRL('y')) {
        return insert_edits_copy(window, key == BK_VIM_CTRL('e'));
    }
    *is_known = bk_vim_key_is_plug(key);
    return true;
}

bool bk_vim_insert_act(bk_vim_window *window, uint32_t typed, bool *is_known) {
    bk_vim_insert *insert = &window->insert;
    BK_ASSERT(insert->start <= bk_vim_size(window));
    const uint32_t row = bk_vim_place_of(window, insert->start).row;
    const bool is_good = insert_edits_act(window, typed, is_known);
    // Where the insert started is a column of its line. If that is shorter now, it is its end, and
    // not a letter of the next one.
    const uint32_t end = row <= bk_vim_row_last(window) ? bk_vim_line_end(window, row)
                                                        : bk_vim_size(window);
    if (insert->start > end) insert->start = end;
    BK_ASSERT(insert->start <= bk_vim_size(window));
    return is_good;
}

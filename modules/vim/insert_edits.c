// The keys of Insert mode that change the text around the cursor: Backspace, Enter, Tab, CTRL-W and
// the others.
#define BLK_UNSTABLE
#include "vim/insert_parts.h"

#include "base/assert.h"
#include "base/utf8.h"

#include "vim/edits.h"
#include "vim/indents.h"
#include "vim/insert.h"
#include "vim/kept.h"
#include "vim/key.h"
#include "vim/letters.h"
#include "vim/lines.h"
#include "vim/near.h"
#include "vim/notation.h"
#include "vim/operators.h"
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
    if (vim->block_window == window->id) vim->block_window = 0;
}

/// Changes a range where only one cursor writes, and leaves the cursor in a place of the new text.
static bool insert_edits_one(
    bk_vim_window *window, uint32_t start, uint32_t end, bk_vim_text text, uint32_t cursor) {
    BK_ASSERT(start <= end);
    BK_ASSERT(cursor <= bk_vim_size(window) + text.size);
    bk_vim_insert_alone(window);
    if (!bk_vim_change(window, start, end, text)) return false;
    bk_vim_replaced_move(&window->insert, start, end, text.size);
    window->cursor = cursor;
    return true;
}

/// In a block, the same bytes go away in each row, but not past the start of its line.
static bool insert_edits_rows_back(bk_vim_window *window, uint32_t bytes) {
    uint32_t *places = window->vim->block_places;
    const uint32_t count = window->insert.block_count;
    BK_ASSERT(count <= window->vim->block_places_max);
    bk_vim_edits edits = bk_vim_edits_open(window);
    uint32_t gone = 0;
    for (uint32_t row = 0; row < count; row += 1) {
        const bk_vim_place at = bk_vim_place_of(window, places[row]);
        bk_vim_near line = bk_vim_near_open(window, at.row);
        const uint32_t column = bk_vim_near_start(
            &line, at.column > bytes ? at.column - bytes : 0U);
        const uint32_t size = at.column - column;
        if (size > 0) {
            bk_vim_edits_add(&edits, places[row] - size, places[row], (bk_vim_text){0});
        }
    }
    if (!bk_vim_edits_apply(window, &edits)) return false;
    // Only now, for what has no room is done again from the same places.
    uint32_t edit = 0;
    for (uint32_t row = 0; row < count; row += 1) {
        if (edit < edits.count && edits.all[edit].end == places[row]) {
            gone += (uint32_t)(edits.all[edit].end - edits.all[edit].start);
            edit += 1;
        }
        places[row] -= gone;
    }
    BK_ASSERT(edit == edits.count);
    BK_ASSERT(window->insert.block_main < count);
    window->cursor = places[window->insert.block_main];
    return true;
}

/// Deletes from a place up to the cursor.
static bool insert_edits_back(bk_vim_window *window, uint32_t start) {
    BK_ASSERT(start <= window->cursor);
    bk_vim_insert *insert = &window->insert;
    const bool is_in_line = bk_vim_place_of(window, start).row ==
                            bk_vim_place_of(window, window->cursor).row;
    BK_ASSERT(window->change_depth > 0);
    if (insert->block_count > 0 && is_in_line) {
        return insert_edits_rows_back(window, window->cursor - start);
    }
    return insert_edits_one(window, start, window->cursor, (bk_vim_text){0}, start);
}

/// Backspace in Replace mode gives back what the last letter took away.
static bool insert_edits_give_back(bk_vim_window *window) {
    BK_ASSERT(window->mode == BK_VIM_REPLACE);
    BK_ASSERT(window->cursor > 0);
    const bk_vim_place at = bk_vim_place_of(window, window->cursor);
    if (at.column == 0) return bk_vim_replaced_back(window, bk_vim_line_end(window, at.row - 1U));
    const uint32_t before = bk_vim_letter_before(window, at);
    return bk_vim_replaced_back(window, window->cursor - (at.column - before));
}

/// The step of Tab and Backspace, or zero for a tab as it is and for one letter.
static uint32_t insert_edits_step(const bk_vim_window *window, bk_vim_place at) {
    const int32_t size = window->buffer->options.soft_tab;
    const uint32_t width = bk_vim_shift_width(window);
    BK_ASSERT(size <= UINT16_MAX);
    BK_ASSERT(width > 0);
    if (window->vim->options.smart_tab && bk_vim_first_letter(window, at.row) >= at.column) {
        return width;
    }
    return size < 0 ? width : (uint32_t)size;
}

/// `'softtabstop'` and `'smarttab'`: Backspace goes to the stop before, and writes spaces if a tab
/// was wider.
static bool insert_edits_soft_back(bk_vim_window *window, bk_vim_place at, uint32_t soft) {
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
    bk_vim_build build = bk_vim_build_open(&window->vim->scratch);
    bk_vim_build_fill(&build, ' ', spaces);
    const uint32_t line_start = window->cursor - at.column;
    if (spaces == 0) return insert_edits_back(window, line_start + to);
    return insert_edits_one(window, line_start + to, window->cursor, bk_vim_build_text(&build),
        line_start + to + spaces);
}

/// Joins the line with the one before it. An insert that started in this one starts now there.
static bool insert_edits_join(bk_vim_window *window, uint32_t row) {
    BK_ASSERT(row > 0);
    BK_ASSERT(window->cursor == bk_vim_line_start(window, row));
    bk_vim_insert *insert = &window->insert;
    const uint32_t start = bk_vim_line_end(window, row - 1U);
    if (bk_vim_place_of(window, insert->start).row == row) insert->start = start;
    if (bk_vim_place_of(window, insert->start_first).row == row) insert->start_first = start;
    return insert_edits_back(window, start);
}

static bool insert_edits_backspace(bk_vim_window *window) {
    if (window->mode == BK_VIM_REPLACE) return insert_edits_give_back(window);
    const bk_vim_place at = bk_vim_place_of(window, window->cursor);
    BK_ASSERT(window->cursor > 0);
    if (at.column == 0) return insert_edits_join(window, at.row);
    bk_vim_near line = bk_vim_near_open(window, at.row);
    BK_ASSERT(at.column <= line.size);
    const uint32_t soft = insert_edits_step(window, at);
    if (soft > 0 && bk_vim_near_is_blank(&line, at.column - 1U)) {
        return insert_edits_soft_back(window, at, soft);
    }
    return insert_edits_back(
        window, window->cursor - at.column + bk_vim_near_before(&line, at.column));
}

static bool insert_edits_delete(bk_vim_window *window) {
    BK_ASSERT(window->change_depth > 0);
    if (window->cursor >= bk_vim_size(window)) return true;
    const bk_vim_place at = bk_vim_place_of(window, window->cursor);
    const uint32_t size = bk_vim_line_size(window, at.row);
    BK_ASSERT(at.column <= size);
    const uint32_t end = at.column >= size
                             ? bk_vim_line_next(window, at.row)
                             : window->cursor - at.column + bk_vim_letter_after(window, at);
    window->insert.indent_row = BK_VIM_NOWHERE;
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

/// Enter in Replace mode, and a Tab of spaces. The first letter takes the place of what goes up to
/// `end`, and the blanks after it of nothing. Backspace goes over them one by one, and then gives
/// back what was there.
static bool insert_edits_over(bk_vim_window *window, uint32_t end, bk_vim_text text) {
    const uint32_t start = window->cursor;
    const bk_vim_text old = bk_vim_copy(window, start, end);
    BK_ASSERT(window->mode == BK_VIM_REPLACE);
    BK_ASSERT(text.size > 0 || window->vim->scratch.is_full);
    if (!bk_vim_replaced_fits(&window->insert, text.size, old.size)) {
        window->vim->scratch.is_full = true;
    }
    if (window->vim->scratch.is_full) return false;
    if (!insert_edits_one(window, start, end, text, start + 1U)) return false;
    bk_vim_replaced_add(window, 1, old);
    bk_vim_replaced_add_blanks(window, text.size - 1U);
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
    if (indents && insert->indent_next != BK_VIM_NOWHERE) {
        bk_vim_indent_write(window, &build, insert->indent_next);
    } else if (indents) {
        bk_vim_build_add(&build, bk_vim_indent_break(window, at));
    }
    insert->indent_next = BK_VIM_NOWHERE;
    const bk_vim_text text = bk_vim_build_text(&build);
    uint32_t start = window->cursor;
    uint32_t end = window->cursor;
    // The blanks that are after the cursor do not go to the new line.
    while (indents && bk_vim_near_is_blank(&line, at.column + (end - window->cursor))) end += 1;
    if (window->mode == BK_VIM_REPLACE) return insert_edits_over(window, end, text);
    // An indentation that nobody typed after does not stay, also with letters after the cursor.
    const bool is_blank = bk_vim_near_blanks(&line) >= at.column;
    if (insert->indent_row == at.row && is_blank) start -= at.column;
    insert->indent_row = text.size > 1U ? at.row + 1U : BK_VIM_NOWHERE;
    BK_ASSERT(start <= window->cursor);
    BK_ASSERT(window->cursor <= end);
    return insert_edits_one(window, start, end, text, start + text.size);
}

static bool insert_edits_tab(bk_vim_window *window) {
    const bk_vim_place at = bk_vim_place_of(window, window->cursor);
    const uint32_t soft = insert_edits_step(window, at);
    const uint32_t tab_size = bk_vim_tab_size(window);
    const bool expands = window->buffer->options.expands_tab;
    // A step that is a tab, and that is not of `'softtabstop'`, does not take the spaces before it.
    const bool is_tab = soft == 0 || (soft == tab_size && window->buffer->options.soft_tab == 0);
    if (!expands && is_tab) return bk_vim_insert_put(window, BK_VIM_TEXT("\t"));
    bk_vim_near line = bk_vim_near_open(window, at.row);
    const uint32_t column = bk_vim_near_columns(&line, at.column, tab_size);
    const uint32_t step = soft > 0 ? soft : tab_size;
    const uint32_t target = column + step - (column % step);
    BK_ASSERT(target > column);
    if (!expands && target % tab_size == 0) { // The spaces before it and this are one tab.
        uint32_t from = at.column;
        while (from > 0 && bk_vim_near_byte(&line, from - 1U) == ' ' &&
               bk_vim_near_columns(&line, from - 1U, tab_size) + tab_size >= target) {
            from -= 1;
        }
        BK_ASSERT(from <= at.column);
        if (from == at.column) return bk_vim_insert_put(window, BK_VIM_TEXT("\t"));
        const uint32_t start = window->cursor - (at.column - from);
        return insert_edits_one(window, start, window->cursor, BK_VIM_TEXT("\t"), start + 1U);
    }
    bk_vim_build build = bk_vim_build_open(&window->vim->scratch);
    bk_vim_build_fill(&build, ' ', target - column);
    const bk_vim_text spaces = bk_vim_build_text(&build);
    if (window->mode != BK_VIM_REPLACE) return bk_vim_insert_put(window, spaces);
    const uint32_t after = at.column < line.size ? bk_vim_near_after(&line, at.column) : line.size;
    window->insert.indent_row = BK_VIM_NOWHERE;
    return insert_edits_over(window, window->cursor + (after - at.column), spaces);
}

/// Where the word before a column starts, or where the insert did, once.
static uint32_t insert_edits_word(const bk_vim_window *window, bk_vim_place at, uint32_t stop) {
    bk_vim_near line = bk_vim_near_open(window, at.row);
    const bk_vim_keywords *keywords = &window->buffer->options.keywords;
    uint32_t to = at.column;
    BK_ASSERT(to <= line.size);
    while (to > 0 && to != stop && bk_vim_near_is_blank(&line, to - 1U)) to -= 1;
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
    const bool replaces = window->mode == BK_VIM_REPLACE;
    if (replaces ? !bk_vim_replaced_back(window, start) : !insert_edits_back(window, start)) {
        return false;
    }
    if (start < window->insert.start) window->insert.start = start;
    if (start < window->insert.start_first) window->insert.start_first = start;
    return true;
}

static bool insert_edits_word_back(bk_vim_window *window) {
    if (window->cursor == 0) return true;
    const bk_vim_place at = bk_vim_place_of(window, window->cursor);
    if (at.column == 0) {
        return insert_edits_delete_to(window, bk_vim_line_end(window, at.row - 1U));
    }
    const bk_vim_place first = bk_vim_place_of(window, window->insert.start_first);
    const bool has_stop = first.row == at.row && first.column < at.column;
    const uint32_t to = insert_edits_word(window, at, has_stop ? first.column : BK_VIM_NOWHERE);
    BK_ASSERT(to < at.column);
    return insert_edits_delete_to(window, window->cursor - (at.column - to));
}

static bool insert_edits_line_back(bk_vim_window *window) {
    if (window->cursor == 0) return true;
    const bk_vim_place at = bk_vim_place_of(window, window->cursor);
    if (at.column == 0) {
        return insert_edits_delete_to(window, bk_vim_line_end(window, at.row - 1U));
    }
    uint32_t to = 0;
    if (window->buffer->options.indents) {
        const uint32_t first = bk_vim_first_column(window, at.row);
        if (first < at.column) to = first;
    }
    const bk_vim_place start = bk_vim_place_of(window, window->insert.start_first);
    if (start.row == at.row && start.column < at.column && start.column > to) to = start.column;
    BK_ASSERT(to < at.column);
    return insert_edits_delete_to(window, window->cursor - (at.column - to));
}

/// Writes the indentation of the line. The cursor goes with the letters after it.
static bool insert_edits_indent(bk_vim_window *window, uint32_t columns) {
    const bk_vim_place at = bk_vim_place_of(window, window->cursor);
    bk_vim_build build = bk_vim_build_open(&window->vim->scratch);
    bk_vim_indent_write(window, &build, columns);
    const bk_vim_text indent = bk_vim_build_text(&build);
    const uint32_t old = bk_vim_first_letter(window, at.row);
    const uint32_t start = window->cursor - at.column;
    const uint32_t column = at.column >= old ? at.column - old + indent.size : indent.size;
    // Of a line without letters, nobody typed it yet.
    if (old < bk_vim_line_size(window, at.row)) window->insert.indent_row = BK_VIM_NOWHERE;
    BK_ASSERT(old <= bk_vim_line_size(window, at.row));
    BK_ASSERT(column >= indent.size);
    return insert_edits_one(window, start, start + old, indent, start + column);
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

/// CTRL-E and CTRL-Y: the letter that is under the cursor, or over it.
static bool insert_edits_copy(bk_vim_window *window, bool is_below) {
    const bk_vim_place at = bk_vim_place_of(window, window->cursor);
    if (is_below ? at.row == bk_vim_row_last(window) : at.row == 0) return true;
    bk_vim_near line = bk_vim_near_open(window, is_below ? at.row + 1U : at.row - 1U);
    const uint32_t from = bk_vim_near_at_column(
        &line, bk_vim_columns_at(window, at), bk_vim_tab_size(window), true);
    if (from >= line.size) return true;
    const uint32_t letter = bk_vim_near_letter(&line, from);
    if (!bk_vim_is_alpha(letter) && !bk_vim_is_digit(letter)) {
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
    bk_vim_keys keys = bk_vim_keys_open(&vim->scratch);
    bk_vim_raw_read(bk_vim_kept_text(&vim->insert_last), &keys);
    BK_ASSERT(keys.count <= vim->insert_last.size);
    return bk_vim_stuff(vim, keys.all, keys.count, false);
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
    switch (key) {
    case BK_VIM_KEY_DELETE:
        return insert_edits_delete(window);
    case BK_VIM_KEY_ENTER:
        return insert_edits_enter(window);
    case BK_VIM_KEY_TAB:
        return insert_edits_tab(window);
    case BK_VIM_CTRL('w'):
        return insert_edits_word_back(window);
    case BK_VIM_CTRL('u'):
        return insert_edits_line_back(window);
    case BK_VIM_CTRL('t'):
        return insert_edits_shift(window, false);
    case BK_VIM_CTRL('d'):
        return insert_edits_shift(window, true);
    case BK_VIM_KEY_INSERT:
        bk_vim_replaced_forget(&window->insert); // What Insert mode writes is not of them.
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
    const bool is_plain = window->mode == BK_VIM_INSERT && window->insert.block_count == 0;
    uint32_t columns = 0;
    if (!is_plain || !bk_vim_indent_closes(window, letter, &columns)) {
        return bk_vim_insert_put(window, text);
    }
    const uint32_t start = window->cursor - bk_vim_place_of(window, window->cursor).column;
    bk_vim_build build = bk_vim_build_open(&window->vim->scratch);
    bk_vim_indent_write(window, &build, columns);
    bk_vim_build_add(&build, text);
    const bk_vim_text whole = bk_vim_build_text(&build);
    window->insert.indent_row = BK_VIM_NOWHERE;
    return insert_edits_one(window, start, window->cursor, whole, start + whole.size);
}

bool bk_vim_insert_act(bk_vim_window *window, uint32_t typed, bool *is_known) {
    BK_ASSERT(!window->insert.is_literal);
    BK_ASSERT(window->insert.paste == BK_VIM_PASTE_NONE);
    *is_known = true;
    window->insert.key_before = window->insert.key_last;
    window->insert.key_last = typed;
    if (bk_vim_key_is_letter(typed)) {
        bk_vim_insert_record(window, typed);
        return insert_edits_letter(window, typed);
    }
    const uint32_t key = insert_edits_same_key(typed);
    if (insert_edits_is_do(key)) {
        bk_vim_insert_record(window, key == BK_VIM_CTRL('v') ? key : typed);
        return insert_edits_do(window, key);
    }
    if (key == BK_VIM_KEY_BACKSPACE) {
        if (window->cursor == 0) return true; // It is not recorded either.
        bk_vim_insert_record(window, typed);
        if (!insert_edits_backspace(window)) return false;
        if (bk_vim_place_of(window, window->cursor).column <= 1U) {
            window->insert.indent_row = BK_VIM_NOWHERE;
        }
        return true;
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

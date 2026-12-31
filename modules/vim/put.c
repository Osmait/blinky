#define BLK_UNSTABLE
#include "vim/put.h"

#include "base/assert.h"
#include "base/seen.h"

#include "blinky_vim.h"
#include "vim/blocks.h"
#include "vim/edits.h"
#include "vim/events.h"
#include "vim/folds.h"
#include "vim/insert.h"
#include "vim/kept.h"
#include "vim/key.h"
#include "vim/lines.h"
#include "vim/notation.h"
#include "vim/operators.h"
#include "vim/pending.h"
#include "vim/registers.h"
#include "vim/room.h"
#include "vim/scratch.h"
#include "vim/structs.h"
#include "vim/typeahead.h"

#include <stdbool.h>
#include <stddef.h>
#include <stdint.h>

/// An area that is going to go away. The put is made once before it does, as if it had gone, and
/// only to know how much both write.
typedef struct put_gone {
    bk_vim_kind kind;
    uint32_t start; // Of letters: their bytes, and the rows that go with them.
    uint32_t end;
    uint32_t rows;
    uint32_t row_first;
    uint32_t row_last;
    bk_vim_block block;
    uint32_t at;     // Where the text goes in its line, without the area.
    uint32_t column; // The same in the screen.
    bool is_all;     // Lines, and no other is left.
    uint64_t edits;
    uint64_t bytes;
} put_gone;

/// A put while it is made. The places are the ones of Vim: `start` and `end` are `[ and `], and
/// all three are of the text after the edits.
typedef struct put_work {
    bk_vim_window *window;
    bk_vim_text text; // Without the last line break, if it is of lines.
    uint32_t lines;
    uint32_t width;
    uint32_t count;
    bk_vim_kind kind;
    bool is_forward;
    bool goes_after;
    bool indents;
    bool splits;    // Lines go between the two parts of the line of the cursor.
    bool is_inside; // Some letters inside of a line, and the cursor stays at the last one.
    uint32_t last;  // The last row of the block that it takes the place of, or zero.
    bk_vim_place at;
    bk_vim_place start;
    bk_vim_place end;
    bk_vim_place cursor;
    bk_vim_edits edits;
    put_gone *gone; // Or NULL, if the put is done and not only counted.
} put_work;

/// Asks the app for the clipboard. The keys of the command wait to be done again.
static bool put_ask(bk_vim_window *window, uint32_t name) {
    struct blk_vim *vim = window->vim;
    // Where something is typed, only the name was of this.
    const bool is_command = window->mode == BK_VIM_NORMAL || bk_vim_is_visual(window->mode);
    const uint32_t count = is_command ? window->pending.keys_count : 0;
    const uint32_t *keys = count > 0 ? window->pending.keys : &name;
    const uint32_t again = count > 0 ? count : 1U;
    const bk_vim_event event = {.request = BLK_VIM_REQUEST_CLIPBOARD_READ, .reg = name};
    BK_ASSERT(name == '+' || name == '*');
    BK_ASSERT(count <= BK_VIM_PENDING_KEYS);
    // They are as if a person typed them, so an error of another command leaves them.
    const bk_vim_typed as = {.is_typed = true, .is_again = true};
    if (!bk_vim_type_first(vim, keys, again, as)) {
        vim->scratch.is_full = true;
        return false;
    }
    if (!bk_vim_request(window, &event, (bk_vim_text){0}, (bk_vim_text){0}, true)) {
        vim->typeahead.count -= again;
        return false;
    }
    vim->blocked.keys_again = again;
    if (is_command) bk_vim_pending_clear(window);
    return true;
}

uint32_t bk_vim_register_clipboard(const struct blk_vim *vim, uint32_t name) {
    const uint32_t clipboards = vim->options.clipboard;
    BK_ASSERT(name < 0x80U);
    BK_ASSERT(clipboards <= (BK_VIM_CLIPBOARD_STAR | BK_VIM_CLIPBOARD_PLUS));
    if (name == '+' || name == '*') return name;
    if (name != 0 || clipboards == 0) return 0;
    return (clipboards & BK_VIM_CLIPBOARD_PLUS) != 0 ? '+' : '*';
}

bk_vim_source bk_vim_register_source(
    bk_vim_window *window, uint32_t name, bk_vim_register_text *text) {
    struct blk_vim *vim = window->vim;
    const uint32_t clipboard = bk_vim_register_clipboard(vim, name);
    const uint32_t own = clipboard != 0 ? clipboard : name == 0 ? '"' : name;
    BK_ASSERT(text != NULL);
    BK_ASSERT(bk_vim_register_is_name(own) || own == '_');
    *text = (bk_vim_register_text){.kind = BK_VIM_CHARS};
    if (own == '_') return BK_VIM_SOURCE_TEXT; // Always there, and with nothing.
    if (own == ':') text->text = bk_vim_kept_text(&vim->command_last);
    if (own == '.') text->text = bk_vim_kept_text(&vim->insert_last);
    if (own == '/') text->text = bk_vim_kept_text(&vim->search.pattern);
    if (own == ':' || own == '.' || own == '/') {
        if (own != '.' && text->text.size == 0) return BK_VIM_SOURCE_NONE;
        text->text = own == '.' ? bk_vim_raw_letters(&vim->scratch, text->text)
                                : bk_vim_text_keep(&vim->scratch, text->text);
        return BK_VIM_SOURCE_TEXT;
    }
    if (clipboard != 0) {
        if (!vim->clipboard_is_fresh) {
            return put_ask(window, own) ? BK_VIM_SOURCE_WAITS : BK_VIM_SOURCE_NONE;
        }
        vim->clipboard_is_fresh = false;
    }
    if (!bk_vim_register_read(&vim->registers, own, text)) return BK_VIM_SOURCE_NONE;
    if (text->text.size == 0 && text->kind == BK_VIM_CHARS) {
        BK_SEEN(VIM_PUT_NOTHING);
        // Who yanked nothing puts nothing. A clipboard with nothing is as one that nobody wrote.
        const bool is_there = clipboard == 0 && bk_vim_register_is_written(&vim->registers, own);
        if (!is_there) return BK_VIM_SOURCE_NONE;
    }
    text->text = bk_vim_text_keep(&vim->scratch, text->text);
    return BK_VIM_SOURCE_TEXT;
}

bool bk_vim_paste_takes(bk_vim_window *window, bk_vim_paste *paste, uint32_t key, bool *is_good) {
    const bool is_enter = key == BK_VIM_KEY_ENTER || key == BK_VIM_CTRL('m') ||
                          key == BK_VIM_CTRL('j');
    const bool is_escape = key == BK_VIM_KEY_ESCAPE || key == BK_VIM_CTRL('[') ||
                           key == BK_VIM_CTRL('c');
    BK_ASSERT(*paste != BK_VIM_PASTE_NONE);
    BK_ASSERT(window->buffer != NULL);
    *is_good = true;
    if (*paste == BK_VIM_PASTE_SUM) {
        if (is_enter || is_escape) *paste = BK_VIM_PASTE_NONE;
        if (is_enter) {
            // The keys were not kept: nothing here could say what they are.
            bk_vim_fail(window, BK_VIM_TEXT("E15: Invalid expression: CTRL-R ="), (bk_vim_text){0});
            *is_good = false;
        }
        return true;
    }
    if (key == '=') {
        *paste = BK_VIM_PASTE_SUM;
        return true;
    }
    if (*paste != BK_VIM_PASTE_NAME) return false;
    if (key == BK_VIM_CTRL('r')) *paste = BK_VIM_PASTE_LETTERS;
    if (key == BK_VIM_CTRL('o')) *paste = BK_VIM_PASTE_PUT;
    if (key == BK_VIM_CTRL('p')) *paste = BK_VIM_PASTE_INDENTED;
    return *paste != BK_VIM_PASTE_NAME;
}

/// The next line of the register, from `at`, which goes after it.
static bk_vim_text put_line(const put_work *work, uint32_t *at) {
    BK_ASSERT(*at <= work->text.size);
    const uint32_t end = bk_vim_text_find(work->text, *at, '\n');
    const bk_vim_text line = bk_vim_text_part(work->text, *at, end);
    BK_ASSERT(end <= work->text.size);
    *at = end < work->text.size ? end + 1U : end;
    return line;
}

/// The line of the put, when the letters of the area are not there.
static bk_vim_text put_row_joined(const bk_vim_window *window, const put_gone *gone, uint32_t row) {
    const uint32_t start = bk_vim_line_start(window, row);
    const uint32_t end = bk_vim_line_end(window, row + gone->rows);
    BK_ASSERT(start <= gone->start);
    bk_vim_build build = bk_vim_build_open(&window->vim->scratch);
    bk_vim_build_add(&build, bk_vim_copy(window, start, gone->start));
    // The area may take the last line break of the text.
    if (gone->end < end) bk_vim_build_add(&build, bk_vim_copy(window, gone->end, end));
    BK_ASSERT(gone->start <= gone->end);
    return bk_vim_build_text(&build);
}

/// A line without the letters of a block.
static bk_vim_text put_row_cut(const bk_vim_window *window, const put_gone *gone, uint32_t row) {
    const bk_vim_text line = bk_vim_line(window, row);
    bk_vim_block block = gone->block;
    BK_ASSERT(gone->kind == BK_VIM_BLOCK);
    bk_vim_block_find(&block, line, BK_VIM_BLOCK_DELETE);
    BK_ASSERT(block.start + block.bytes <= line.size);
    bk_vim_build build = bk_vim_build_open(&window->vim->scratch);
    bk_vim_build_add(&build, bk_vim_text_part(line, 0, block.start));
    if (block.bytes > 0) bk_vim_build_fill(&build, ' ', block.spaces_before + block.spaces_after);
    bk_vim_build_add(&build, bk_vim_text_part(line, block.start + block.bytes, line.size));
    return bk_vim_build_text(&build);
}

/// A row of the text where the put goes.
static bk_vim_text put_row(const put_work *work, uint32_t row) {
    const bk_vim_window *window = work->window;
    const put_gone *gone = work->gone;
    if (gone == NULL || gone->kind == BK_VIM_LINES) return bk_vim_line(window, row);
    BK_ASSERT(gone->row_first <= gone->row_last);
    if (gone->kind == BK_VIM_CHARS) {
        return row == gone->row_first ? put_row_joined(window, gone, row)
                                      : bk_vim_line(window, row + gone->rows);
    }
    BK_ASSERT(gone->kind == BK_VIM_BLOCK);
    const bool is_cut = row >= gone->row_first && row <= gone->row_last;
    return is_cut ? put_row_cut(window, gone, row) : bk_vim_line(window, row);
}

static void put_add(put_work *work, uint32_t start, uint32_t end, bk_vim_text text) {
    BK_ASSERT(start <= end);
    if (work->gone == NULL) {
        bk_vim_edits_add(&work->edits, start, end, text);
        return;
    }
    BK_ASSERT(work->edits.count == 0);
    work->gone->edits += 1;
    work->gone->bytes += text.size;
}

/// What `]p` does with the indentation: the first line has the one of the cursor, and the others
/// move with it.
typedef struct put_indent {
    uint32_t wanted;
    int64_t difference;
    bool is_known;
} put_indent;

/// The first line that has something says how much all of them move.
static void put_indent_know(put_indent *indent, uint32_t columns) {
    if (indent->is_known) return;
    indent->difference = (int64_t)indent->wanted - columns;
    indent->is_known = true;
}

/// A line that has `columns` of indentation, with the one that it gets.
static void put_add_indented(const put_work *work, bk_vim_build *build, bk_vim_text line,
    uint32_t columns, const put_indent *indent) {
    const int64_t wanted = (int64_t)columns + indent->difference;
    BK_ASSERT(indent->is_known);
    BK_ASSERT(wanted <= UINT32_MAX);
    bk_vim_indent_write(work->window, build, wanted < 0 ? 0U : (uint32_t)wanted);
    bk_vim_build_add(build, bk_vim_text_part(line, bk_vim_blanks(line), line.size));
}

static void put_add_line(
    const put_work *work, bk_vim_build *build, bk_vim_text line, put_indent *indent) {
    const uint32_t tab_size = bk_vim_tab_size(work->window);
    BK_ASSERT(tab_size > 0);
    if (!work->indents || line.size == 0) {
        bk_vim_build_add(build, line);
        return;
    }
    const uint32_t columns = bk_vim_indent_columns(line, tab_size);
    put_indent_know(indent, columns);
    put_add_indented(work, build, line, columns, indent);
}

/// The indentation of the line that lines go next to. The one of a line that is split is what its
/// first part has.
static uint32_t put_wanted(const put_work *work) {
    const uint32_t row = work->at.row;
    BK_ASSERT(work->kind == BK_VIM_LINES);
    BK_ASSERT(row <= bk_vim_row_last(work->window));
    const uint32_t tab_size = bk_vim_tab_size(work->window);
    const bool is_cut = work->gone != NULL && work->gone->kind == BK_VIM_BLOCK;
    if (work->gone != NULL && work->gone->is_all) return 0; // It is an empty line.
    if (!work->splits && is_cut) return bk_vim_indent_columns(put_row(work, row), tab_size);
    if (!work->splits) return bk_vim_indent_in(work->window, row);
    const bk_vim_text first = bk_vim_text_part(bk_vim_line(work->window, row), 0, work->at.column);
    return bk_vim_indent_columns(first, tab_size);
}

/// Whole lines, before or after the one of the cursor, or between its two parts.
static void put_lines(put_work *work) {
    bk_vim_window *window = work->window;
    bk_vim_build build = bk_vim_build_open(&window->vim->scratch);
    put_indent indent = {.wanted = put_wanted(work)};
    const bool is_next = work->is_forward && !work->splits &&
                         bk_vim_fold_ends(window, work->at.row);
    const bool breaks_before = work->is_forward && !is_next;
    uint32_t place = bk_vim_line_start(window, work->at.row);
    if (work->splits) {
        place += work->at.column;
    } else if (is_next) {
        place = bk_vim_line_next(window, work->at.row);
    } else if (work->is_forward) {
        place = bk_vim_line_end(window, work->at.row);
    }
    uint32_t first_blanks = 0;
    uint32_t first_size = 0;
    uint32_t size = 0; // Of the last line as it is written, with the indentation that it gets.
    BK_ASSERT(work->count > 0);
    for (uint32_t time = 0; time < work->count && !build.scratch->is_full; time += 1) {
        uint32_t at = 0;
        for (uint32_t index = 0; index < work->lines; index += 1) {
            if (breaks_before) bk_vim_build_letter(&build, '\n');
            const uint32_t before = build.size;
            put_add_line(work, &build, put_line(work, &at), &indent);
            size = build.size - before;
            if (time == 0 && index == 0) {
                const bk_vim_text first = bk_vim_text_part(
                    bk_vim_build_text(&build), before, build.size);
                first_blanks = bk_vim_blanks(first);
                first_size = first.size;
            }
            if (!breaks_before) bk_vim_build_letter(&build, '\n');
        }
    }
    if (work->splits) bk_vim_build_letter(&build, '\n');
    work->edits.are_lines = !work->splits;
    work->edits.is_last_below = breaks_before && !work->splits;
    put_add(work, place, place, bk_vim_build_text(&build));
    const uint32_t row = work->at.row + (work->is_forward ? 1U : 0U);
    const uint64_t last = (uint64_t)row + ((uint64_t)work->lines * work->count) - 1U;
    BK_ASSERT(first_blanks <= first_size);
    if (last > UINT32_MAX - 2U) window->vim->scratch.is_full = true;
    work->start = (bk_vim_place){.row = row};
    work->end = (bk_vim_place){.row = (uint32_t)last, .column = size > 1 ? size - 1U : 0U};
    work->cursor = (bk_vim_place){.row = row, .column = first_blanks};
    if (work->goes_after) work->cursor = (bk_vim_place){.row = (uint32_t)last + 1U};
}
/// The last line of letters that are put, which is one with the text that comes after them. When it
/// has only blanks, the ones of that text are of its indentation too.
typedef struct put_tail {
    uint32_t columns;
    uint32_t taken; // Bytes of what comes after that are in `columns`.
    bool is_as_it_is;
} put_tail;

static put_tail put_tail_of(const put_work *work, bk_vim_text last, bk_vim_text after) {
    const uint32_t tab_size = bk_vim_tab_size(work->window);
    BK_ASSERT(tab_size > 0);
    BK_ASSERT(work->kind == BK_VIM_CHARS);
    if (!work->indents || (last.size == 0 && after.size == 0)) {
        return (put_tail){.is_as_it_is = true};
    }
    put_tail tail = {.columns = bk_vim_indent_columns(last, tab_size)};
    if (bk_vim_blanks(last) < last.size) return tail;
    tail.taken = bk_vim_blanks(after);
    if (tail.taken == 0) return tail;
    bk_vim_build both = bk_vim_build_open(&work->window->vim->scratch);
    bk_vim_build_add(&both, last);
    bk_vim_build_add(&both, bk_vim_text_part(after, 0, tail.taken));
    tail.columns = bk_vim_indent_columns(bk_vim_build_text(&both), tab_size);
    return tail;
}

/// Letters with line breaks between them.
static void put_letters(put_work *work) {
    bk_vim_window *window = work->window;
    const bk_vim_text line = put_row(work, work->at.row);
    if (window->vim->scratch.is_full) return; // Nothing is put.
    put_indent indent = {.wanted = bk_vim_indent_columns(line, bk_vim_tab_size(window))};
    uint32_t at = 0;
    const bk_vim_text first = put_line(work, &at);
    bk_vim_text last = first;
    BK_ASSERT(work->lines > 1);
    BK_ASSERT(work->at.column <= line.size);
    for (uint32_t index = 1; index < work->lines; index += 1) last = put_line(work, &at);
    // After each copy comes the next one, and after all of them, the rest of the line.
    const put_tail between = put_tail_of(work, last, first);
    const put_tail end = put_tail_of(
        work, last, bk_vim_text_part(line, work->at.column, line.size));
    bk_vim_build build = bk_vim_build_open(&window->vim->scratch);
    uint32_t size = 0; // Of the last line as it is written. Vim takes the one of the first copy.
    for (uint32_t time = 0; time < work->count && !build.scratch->is_full; time += 1) {
        const put_tail *tail = time + 1U < work->count ? &between : &end;
        at = 0;
        (void)put_line(work, &at);
        bk_vim_build_add(&build, bk_vim_text_part(first, time > 0 ? between.taken : 0, first.size));
        for (uint32_t index = 1; index + 1U < work->lines; index += 1) {
            bk_vim_build_letter(&build, '\n');
            put_add_line(work, &build, put_line(work, &at), &indent);
        }
        bk_vim_build_letter(&build, '\n');
        const uint32_t before = build.size;
        if (tail->is_as_it_is) {
            bk_vim_build_add(&build, last);
        } else {
            put_indent_know(&indent, end.is_as_it_is ? between.columns : end.columns);
            put_add_indented(work, &build, last, tail->columns, &indent);
        }
        const uint32_t written = build.size - before;
        if (time == 0) size = written > tail->taken ? written - tail->taken : 0;
    }
    const uint32_t place = work->gone == NULL ? bk_vim_byte_of(window, work->at) : 0U;
    put_add(work, place, place + end.taken, bk_vim_build_text(&build));
    const uint64_t row = work->at.row + ((uint64_t)(work->lines - 1U) * work->count);
    if (row > UINT32_MAX - 2U) window->vim->scratch.is_full = true;
    work->start = work->at;
    work->end = (bk_vim_place){.row = (uint32_t)row, .column = size > 1 ? size - 1U : 0U};
    work->cursor = work->at;
    if (!work->goes_after) return;
    work->cursor = (bk_vim_place){.row = (uint32_t)row, .column = size};
    if (size == 1U) work->end = work->cursor; // Vim says it so, only for a line of one byte.
}

/// A put of nothing is a step of undo, as in Vim: a letter of the line in the place of itself. An
/// empty line has none, and then there is no step, as with `gUU`.
static void put_same(put_work *work) {
    const bk_vim_window *window = work->window;
    const uint32_t size = bk_vim_line_size(window, work->at.row);
    BK_ASSERT(work->text.size == 0);
    BK_ASSERT(work->edits.count == 0);
    if (work->gone != NULL) {
        work->gone->edits += 1;
        return;
    }
    if (size == 0) return;
    bk_vim_place at = work->at;
    if (at.column >= size) at.column = bk_vim_last_column(window, at.row);
    const uint32_t line = bk_vim_line_start(window, at.row);
    const uint32_t start = line + at.column;
    const uint32_t end = line + bk_vim_letter_after(window, at);
    work->edits.are_same = true;
    put_add(work, start, end, bk_vim_copy(window, start, end));
}

/// Letters of one line. In the place of a block they go in each one of the rows that it had.
static void put_in_line(put_work *work) {
    bk_vim_window *window = work->window;
    const uint32_t row = work->at.row;
    const uint32_t rows_last = work->last > row ? work->last : row;
    const uint32_t column = work->gone != NULL ? work->gone->column
                                               : bk_vim_columns_at(window, work->at);
    bk_vim_build build = bk_vim_build_open(&window->vim->scratch);
    BK_ASSERT(work->lines == 1);
    BK_ASSERT(work->count > 0);
    work->start = work->at;
    work->end = work->at;
    work->cursor = work->at;
    if (work->text.size == 0) {
        put_same(work);
        return;
    }
    for (uint32_t time = 0; time < work->count && !build.scratch->is_full; time += 1) {
        bk_vim_build_add(&build, work->text);
    }
    const bk_vim_text text = bk_vim_build_text(&build);
    for (uint32_t other = row; other <= rows_last && other <= bk_vim_row_last(window); other += 1) {
        uint32_t at = work->at.column;
        if (other > row) {
            if (bk_vim_columns_in(window, other) < column) continue;
            at = bk_vim_column_byte(window, other, column, true);
            if (at > bk_vim_line_size(window, other)) continue;
        }
        const uint32_t place = bk_vim_line_start(window, other) + at;
        put_add(work, place, place, text);
    }
    if (text.size == 0) return;
    const uint32_t letter = text.size - bk_vim_step_before(text, text.size);
    work->end.column = work->at.column + text.size - letter;
    work->cursor.column = work->goes_after ? work->at.column + text.size : work->end.column;
    work->is_inside = !work->goes_after;
}

/// What a line of a block does in a line of the text.
typedef struct put_cell {
    uint32_t at;
    uint32_t cut;    // The tab that the column cuts goes away.
    uint32_t before; // Spaces.
    uint32_t after;
    bool is_short;
} put_cell;

static put_cell put_cell_find(bk_vim_text line, uint32_t column, uint32_t tab_size) {
    uint32_t columns = 0;
    uint32_t taken = 0;
    uint32_t at = 0;
    while (columns < column && at < line.size) {
        const uint32_t next = bk_vim_step_after(line, at);
        taken = bk_vim_letter_columns(line, at, next, columns, tab_size);
        columns += taken;
        at = next;
    }
    put_cell cell = {
        .at = at, .is_short = columns < column || (columns == column && at >= line.size)};
    BK_ASSERT(at <= line.size);
    if (columns < column) {
        cell.before = column - columns;
    } else if (columns > column) {
        cell.after = columns - column;
        cell.before = taken - cell.after;
        cell.at = bk_vim_step_before(line, at);
        cell.cut = at - cell.at;
        if (line.bytes[cell.at] != '\t') {
            cell.cut = 0;
            cell.after = 0;
        }
    }
    BK_ASSERT(cell.at + cell.cut <= line.size);
    return cell;
}

/// How wide a line of a block is. Vim measures each letter as if it was the first one.
static uint32_t put_columns(bk_vim_text line, uint32_t tab_size) {
    uint32_t columns = 0;
    uint32_t at = 0;
    BK_ASSERT(tab_size > 0);
    while (at < line.size) {
        const uint32_t next = bk_vim_step_after(line, at);
        columns += bk_vim_letter_columns(line, at, next, 0, tab_size);
        at = next;
    }
    BK_ASSERT(at == line.size);
    return columns;
}

/// Writes a line of the block, as many times as the count says, and says how many bytes it took.
static uint32_t put_cell_write(
    const put_work *work, bk_vim_build *build, bk_vim_text line, const put_cell *cell) {
    const uint32_t first = build->size;
    const uint32_t columns = put_columns(line, bk_vim_tab_size(work->window));
    BK_ASSERT(work->count > 0);
    const uint32_t spaces = work->width > columns ? work->width - columns : 0;
    bk_vim_build_fill(build, ' ', cell->before);
    for (uint32_t time = 0; time < work->count && !build->scratch->is_full; time += 1) {
        bk_vim_build_add(build, line);
        if (time + 1U < work->count || !cell->is_short) bk_vim_build_fill(build, ' ', spaces);
    }
    bk_vim_build_fill(build, ' ', cell->after);
    BK_ASSERT(build->size >= first);
    return build->size - first;
}

/// The column where the block goes. The cursor goes after its letter with `p`.
static uint32_t put_block_column(put_work *work) {
    bk_vim_window *window = work->window;
    const uint32_t size = bk_vim_line_size(window, work->at.row);
    uint32_t column = 0;
    uint32_t last = 0;
    bk_vim_letter_edges(window, work->at, &column, &last);
    BK_ASSERT(work->at.column <= size);
    if (work->is_forward && work->at.column < size) {
        column = last + 1U;
        work->at.column = bk_vim_letter_after(window, work->at);
    }
    BK_ASSERT(work->at.column <= size);
    return column;
}

static void put_block(put_work *work) {
    bk_vim_window *window = work->window;
    const uint32_t tab_size = bk_vim_tab_size(window);
    const uint32_t gone = work->gone != NULL ? work->gone->rows : 0U;
    const uint32_t row_last = bk_vim_row_last(window) - gone;
    const uint32_t column = work->gone != NULL ? work->gone->column : put_block_column(work);
    uint32_t at = 0;
    uint32_t end_column = 0;
    bk_vim_build build = bk_vim_build_open(&window->vim->scratch);
    BK_ASSERT(work->lines > 0);
    for (uint32_t index = 0; index < work->lines && !window->vim->scratch.is_full; index += 1) {
        const uint32_t row = work->at.row + index;
        const bool is_new = row > row_last;
        const bk_vim_text line = is_new ? (bk_vim_text){0} : put_row(work, row);
        const put_cell cell = put_cell_find(line, column, tab_size);
        // The new lines go with the last one of the text, in the same edit.
        if (is_new) {
            bk_vim_build_letter(&build, '\n');
        } else {
            build = bk_vim_build_open(&window->vim->scratch);
        }
        const uint32_t bytes = put_cell_write(work, &build, put_line(work, &at), &cell);
        const uint32_t size = line.size - cell.cut + bytes;
        if (index == 0) {
            work->start = (bk_vim_place){.row = row, .column = work->at.column + cell.before};
        }
        end_column = cell.at + bytes;
        end_column = end_column > 0 ? end_column - 1U : 0U;
        if (end_column > size) end_column = size;
        work->cursor = (bk_vim_place){
            .row = row, .column = end_column + 1U > size ? size : end_column + 1U};
        if (is_new) continue;
        const uint32_t start = bk_vim_line_start(window, row);
        uint32_t end = start + cell.at + cell.cut;
        if (row == row_last && index + 1U < work->lines) {
            bk_vim_build_add(&build, bk_vim_text_part(line, cell.at + cell.cut, line.size));
            end = start + line.size;
        }
        if (row < row_last || index + 1U == work->lines) {
            put_add(work, start + cell.at, end, bk_vim_build_text(&build));
        } else {
            work->end.column = start + cell.at; // Until the edit is complete.
            work->end.row = end;
        }
    }
    const uint32_t rows_end = work->at.row + work->lines - 1U;
    if (window->vim->scratch.is_full) return; // It stopped before the last line of the text.
    if (rows_end > row_last) {
        put_add(work, work->end.column, work->end.row, bk_vim_build_text(&build));
    }
    work->end = (bk_vim_place){.row = rows_end, .column = end_column};
    if (!work->goes_after) work->cursor = work->start;
}

/// `. is where the text starts, and not where the cursor goes. The same letters in each row of a
/// block are one change after another, so it is in the last one.
static uint32_t put_changed(const put_work *work, bk_vim_place start) {
    const bk_vim_edits *edits = &work->edits;
    BK_ASSERT(work->lines > 0);
    BK_ASSERT(start.row <= bk_vim_row_last(work->window));
    if (work->kind == BK_VIM_BLOCK) return bk_vim_line_start(work->window, start.row);
    const bool is_in_line = work->kind == BK_VIM_CHARS && work->lines == 1 && edits->count > 0;
    if (!is_in_line) return bk_vim_byte_of(work->window, start);
    return bk_vim_edits_move(edits, (uint32_t)edits->all[edits->count - 1U].start, false);
}

/// Does the edits, and leaves the cursor and the marks.
static bool put_end(put_work *work) {
    bk_vim_window *window = work->window;
    BK_ASSERT(window->change_depth > 0);
    if (window->vim->scratch.is_full) return false;
    if (work->edits.count > 0 && !bk_vim_edits_apply(window, &work->edits)) return false;
    const uint32_t last = bk_vim_row_last(window);
    if (work->cursor.row > last) work->cursor = (bk_vim_place){.row = last};
    if (work->start.row > last) work->start.row = last;
    if (work->end.row > last) work->end.row = last;
    // Where something is typed, the cursor may be after the last letter.
    const bool is_typing = window->mode == BK_VIM_INSERT || window->mode == BK_VIM_REPLACE;
    window->cursor = is_typing ? bk_vim_byte_of(window, bk_vim_in_line(window, work->cursor))
                               : bk_vim_byte_on_letter(window, work->cursor);
    window->wants_again = true;
    // After `gp` at the end of a line it is after its last letter, where the cursor cannot be.
    uint32_t after = bk_vim_byte_of(window, bk_vim_in_line(window, work->cursor));
    if (work->is_inside) {
        const uint32_t row = bk_vim_line_start(window, work->cursor.row);
        after = row + bk_vim_letter_after(window, work->cursor);
    }
    // Also if the put deleted some lines before. One in the middle of what is typed is no command.
    if (!is_typing) bk_vim_insert_goes_on(window, after);
    const bk_vim_place start = bk_vim_in_line(window, work->start);
    const bk_vim_place end = bk_vim_in_line(window, work->end);
    // Not `bk_vim_change_marks`: a block with nothing in it may end before it starts, as in Vim.
    bk_vim_mark *const marks = window->buffer->specials;
    bk_vim_mark_set(window, &marks[BK_VIM_MARK_START], bk_vim_byte_of(window, start));
    bk_vim_mark_set(window, &marks[BK_VIM_MARK_END], bk_vim_byte_of(window, end));
    if (!is_typing) window->change_mark = put_changed(work, start);
    BK_ASSERT(window->cursor <= bk_vim_size(window));
    return true;
}

/// How wide a block is. The one that comes from the app does not say it, and then it is as wide as
/// its widest line. `lines` is its text with one byte for each line break.
static uint32_t put_width(
    const bk_vim_window *window, const bk_vim_register_text *text, bk_vim_text lines) {
    if (text->kind != BK_VIM_BLOCK || text->width > 0) return text->width;
    const uint32_t tab_size = bk_vim_tab_size(window);
    uint32_t widest = 0;
    uint32_t start = 0;
    BK_ASSERT(lines.bytes != NULL || lines.size == 0);
    while (start < lines.size) {
        uint32_t end = start;
        while (end < lines.size && lines.bytes[end] != '\n') end += 1;
        const uint32_t columns = put_columns(bk_vim_text_part(lines, start, end), tab_size);
        if (columns > widest) widest = columns;
        start = end + 1U;
    }
    BK_ASSERT(widest <= BK_VIM_COLUMN_MAX);
    return widest;
}

static put_work put_open(bk_vim_window *window, const bk_vim_register_text *text,
    const bk_vim_put_how *how, bk_vim_place at) {
    BK_ASSERT(how->count > 0);
    const bk_vim_text lines = bk_vim_text_breaks(&window->vim->scratch, text->text, true);
    put_work work = {.window = window,
        .text = lines,
        .width = put_width(window, text, lines),
        .count = how->count,
        .kind = text->kind,
        .is_forward = !how->is_before,
        .goes_after = how->goes_after,
        .indents = how->indents,
        .at = at,
        .edits = bk_vim_edits_open(window)};
    const uint32_t size = work.text.size;
    if (work.kind == BK_VIM_LINES && size > 0 && work.text.bytes[size - 1U] == '\n') {
        work.text.size -= 1;
    }
    if (how->as_lines) work.kind = BK_VIM_LINES;
    if (work.kind == BK_VIM_LINES) {
        const bk_vim_fold fold = bk_vim_fold_of(window, work.at.row);
        work.at.row = how->is_before ? fold.first : fold.last;
    }
    work.lines = bk_vim_text_count(work.text, '\n') + 1U;
    BK_ASSERT(work.lines > 0);
    return work;
}

/// `do_put` of Vim, without its edits.
static void put_make(put_work *work) {
    BK_ASSERT(work->lines > 0);
    BK_ASSERT(work->kind <= BK_VIM_BLOCK);
    if (work->kind == BK_VIM_LINES) {
        put_lines(work);
    } else if (work->kind == BK_VIM_BLOCK) {
        put_block(work);
    } else {
        if (work->is_forward && work->text.size > 0) {
            work->at.column = bk_vim_letter_after(work->window, work->at);
        }
        if (work->lines == 1) {
            put_in_line(work);
        } else {
            put_letters(work);
        }
    }
}

static bool put_do(put_work *work) {
    BK_ASSERT(work->gone == NULL);
    put_make(work);
    return put_end(work);
}

bool bk_vim_put_nothing(bk_vim_window *window, uint32_t name) {
    if (name == ':' || name == '/') {
        bk_vim_fail(window,
            name == ':' ? BK_VIM_TEXT("E30: No previous command line")
                        : BK_VIM_TEXT("E35: No previous regular expression"),
            (bk_vim_text){0});
        return false;
    }
    bk_vim_build build = bk_vim_build_open(&window->vim->scratch);
    bk_vim_build_letter(&build, name == 0 ? '"' : name);
    BK_ASSERT(build.size > 0 || window->vim->scratch.is_full);
    bk_vim_fail(window, BK_VIM_TEXT("E353: Nothing in register "), bk_vim_build_text(&build));
    BK_ASSERT(window->message.size > 0);
    return false;
}

bool bk_vim_put_untyped(bk_vim_window *window) {
    BK_ASSERT(!window->vim->has_insert_last);
    if (window->vim->lost_insert_last) {
        BK_SEEN(VIM_INSERT_LOST);
        bk_vim_fail(
            window, BK_VIM_TEXT("The last insert was too long to be kept"), (bk_vim_text){0});
        return false;
    }
    bk_vim_fail(window, BK_VIM_TEXT("E29: No inserted text yet"), (bk_vim_text){0});
    BK_ASSERT(window->message.size > 0);
    return false;
}

/// `".` is what was typed in the last insert, so it is typed again: a Backspace in it deletes, and
/// each line gets its indentation. `first` is what starts the insert. With `are_lines` it is in a
/// line of its own. No keys if nothing was typed.
static bk_vim_keys put_typed_keys(
    const bk_vim_window *window, const bk_vim_put_how *how, uint32_t first, bool are_lines) {
    struct blk_vim *vim = window->vim;
    const bk_vim_text last = bk_vim_kept_text(&vim->insert_last);
    const bk_vim_place at = bk_vim_place_of(window, window->cursor);
    const uint32_t size = bk_vim_line_size(window, at.row);
    const bool has_after = at.column < size && bk_vim_letter_after(window, at) < size;
    BK_ASSERT(how->reg == '.');
    BK_ASSERT(how->count > 0);
    bk_vim_keys keys = bk_vim_keys_open(&vim->scratch);
    if (last.size == 0) return keys;
    bk_vim_keys_add(&keys, first);
    for (uint32_t time = 0; time < how->count && !vim->scratch.is_full; time += 1) {
        bk_vim_raw_read(last, &keys);
        if (!are_lines || time + 1U == how->count) continue;
        bk_vim_keys_add(&keys, BK_VIM_KEY_ENTER); // The next one starts without indentation.
        bk_vim_keys_add(&keys, ' ');
        bk_vim_keys_add(&keys, BK_VIM_CTRL('u'));
    }
    bk_vim_keys_add(&keys, BK_VIM_KEY_ESCAPE);
    if (are_lines) {
        bk_vim_keys_add(&keys, how->goes_after ? 'j' : 'g');
        bk_vim_keys_add(&keys, how->goes_after ? '0' : '\'');
        if (!how->goes_after) bk_vim_keys_add(&keys, '[');
    } else if (how->goes_after && has_after) {
        bk_vim_keys_add(&keys, 'l');
    }
    return keys;
}

static bool put_type(bk_vim_window *window, const bk_vim_keys *keys) {
    struct blk_vim *vim = window->vim;
    BK_ASSERT(window->change_depth == 0 || vim->frames_count > 0); // `:normal` is one change.
    if (vim->scratch.is_full) return false;
    if (keys->count == 0) return true;
    // After CTRL-O these are all of one command.
    if (window->insert.one_command != 0) window->insert.one_command_keys = vim->typeahead.count;
    BK_ASSERT(keys->all != NULL);
    return bk_vim_stuff(vim, keys->all, keys->count, false);
}

bool bk_vim_put_typed(bk_vim_window *window, const bk_vim_region *region, bk_vim_mode mode,
    const bk_vim_put_how *how, bool keeps) {
    const bool are_lines = mode == BK_VIM_VISUAL_LINE;
    BK_ASSERT(how->reg == '.');
    BK_ASSERT(bk_vim_is_visual(mode));
    if (!window->vim->has_insert_last) return bk_vim_put_untyped(window);
    const bk_vim_keys keys = put_typed_keys(window, how, are_lines ? 'i' : 'c', are_lines);
    if (window->vim->scratch.is_full) return false; // Before anything is deleted.
    const bk_vim_put_how hole = {.reg = '_', .count = 1, .is_before = how->is_before};
    if (are_lines && !bk_vim_put_region(window, region, mode, &hole, keeps)) return false;
    return put_type(window, &keys);
}

bool bk_vim_put(bk_vim_window *window, const bk_vim_put_how *how) {
    if (how->reg == '.') {
        if (!window->vim->has_insert_last) return bk_vim_put_untyped(window);
        const bk_vim_keys keys = put_typed_keys(window, how, how->is_before ? 'i' : 'a', false);
        return put_type(window, &keys);
    }
    bk_vim_register_text text = {0};
    const bk_vim_source source = bk_vim_register_source(window, how->reg, &text);
    BK_ASSERT(how->count > 0);
    if (source == BK_VIM_SOURCE_WAITS) return true;
    if (source == BK_VIM_SOURCE_NONE) return bk_vim_put_nothing(window, how->reg);
    return bk_vim_put_text(window, &text, how);
}

bool bk_vim_put_text(
    bk_vim_window *window, const bk_vim_register_text *text, const bk_vim_put_how *how) {
    BK_ASSERT(how->count > 0);
    put_work work = put_open(window, text, how, bk_vim_place_of(window, window->cursor));
    bk_vim_change_begin(window);
    const bool is_done = put_do(&work);
    bk_vim_change_end(window);
    BK_ASSERT(window->cursor <= bk_vim_size(window));
    return is_done;
}

/// Where the text goes after the area went away: after the cursor if the end of a line, or of the
/// text, pushed it back.
static bool put_is_after(
    const bk_vim_window *window, const bk_vim_region *region, bk_vim_mode mode) {
    const bk_vim_place at = bk_vim_place_of(window, window->cursor);
    const uint32_t mark = bk_vim_mark_place(window, &window->buffer->specials[BK_VIM_MARK_START]);
    BK_ASSERT(at.row <= bk_vim_row_last(window));
    BK_ASSERT(bk_vim_is_visual(mode));
    const bk_vim_place start = bk_vim_place_of(
        window, mark == BK_VIM_NOWHERE ? window->cursor : mark);
    // The mark went with the cursor to the line before, so it does not say where the lines were.
    if (mode == BK_VIM_VISUAL_LINE) return at.row < region->start.row;
    return at.column < start.column;
}

/// If the area was all the text, an empty line is left after what was put.
static bool put_drop_line(bk_vim_window *window) {
    const uint32_t last = bk_vim_row_last(window);
    BK_ASSERT(window->change_depth > 0);
    if (last == 0 || bk_vim_line_size(window, last) > 0) return true;
    const uint32_t cursor = window->cursor;
    const uint32_t start = bk_vim_line_end(window, last - 1U);
    if (!bk_vim_change(window, start, bk_vim_size(window), (bk_vim_text){0})) return false;
    window->cursor = cursor > bk_vim_size(window) ? bk_vim_size(window) : cursor;
    // The insert of a CTRL-O was to go on in that line, and it does after the last letter.
    if (cursor > bk_vim_size(window)) bk_vim_insert_goes_on(window, bk_vim_size(window));
    window->cursor = bk_vim_byte_on_letter(window, bk_vim_place_of(window, window->cursor));
    BK_ASSERT(window->cursor <= bk_vim_size(window));
    return true;
}

static bool put_area(bk_vim_window *window, const bk_vim_region *region, bk_vim_mode mode,
    const bk_vim_register_text *text, const bk_vim_put_how *how, bool keeps) {
    const bk_vim_place end = bk_vim_place_of(window, window->cursor);
    const uint32_t anchor_row = bk_vim_place_of(window, window->anchor).row;
    const bool is_all = mode == BK_VIM_VISUAL_LINE && region->start.row == 0 &&
                        region->end.row == bk_vim_row_last(window);
    // No line is left, or there was none. One that is there and has nothing stays below, as in Vim.
    const bool is_empty = bk_vim_lines_none(window) || (is_all && bk_vim_size(window) > 0);
    BK_ASSERT(window->change_depth > 0);
    if (!bk_vim_operate(window, BK_VIM_OP_DELETE, region, keeps ? '_' : 0U, 1)) return false;
    if (text == NULL) {
        // Lines go away as with `d`, but the cursor is where they would be put.
        if (mode == BK_VIM_VISUAL_LINE) {
            const uint32_t row = bk_vim_place_of(window, window->cursor).row;
            window->cursor = bk_vim_line_start(window, row);
            window->wants_again = true;
        }
        return bk_vim_put_nothing(window, how->reg);
    }
    bk_vim_put_how own = *how;
    own.is_before = !put_is_after(window, region, mode);
    own.as_lines = mode == BK_VIM_VISUAL_LINE;
    put_work work = put_open(window, text, &own, bk_vim_place_of(window, window->cursor));
    // Only a block still has its rows. The letters that were selected are one line now.
    if (mode == BK_VIM_VISUAL_BLOCK) work.last = end.row > anchor_row ? end.row : anchor_row;
    if (text->kind == BK_VIM_LINES && mode == BK_VIM_VISUAL) {
        if (work.is_forward) work.at.column = bk_vim_letter_after(window, work.at);
        work.splits = true;
        work.is_forward = true;
    }
    if (text->kind == BK_VIM_LINES && mode == BK_VIM_VISUAL_BLOCK && !how->is_before) {
        const uint32_t last = bk_vim_row_last(window);
        work.at = (bk_vim_place){.row = end.row > last ? last : end.row};
        work.is_forward = true;
    }
    if (!put_do(&work)) return false;
    BK_ASSERT(window->mode == BK_VIM_NORMAL);
    return !is_empty || put_drop_line(window);
}

/// Where a text goes in the place of a block: where the delete leaves the cursor, or after it, as
/// `put_is_after` says. `cursor` and `mark` are bytes of the first row, and after the letters of a
/// line they are on its last one.
static void put_gone_place(
    const bk_vim_window *window, put_gone *gone, uint32_t cursor, uint32_t mark) {
    const bk_vim_text line = put_row_cut(window, gone, gone->row_first);
    const uint32_t tab_size = bk_vim_tab_size(window);
    const uint32_t start = mark < line.size ? mark : line.size;
    BK_ASSERT(gone->kind == BK_VIM_BLOCK);
    if (cursor >= line.size) cursor = line.size > 0 ? bk_vim_step_before(line, line.size) : 0;
    const uint32_t end = cursor < start ? bk_vim_step_after(line, cursor) : cursor;
    while (gone->at < end) {
        const uint32_t next = bk_vim_step_after(line, gone->at);
        gone->column += bk_vim_letter_columns(line, gone->at, next, gone->column, tab_size);
        gone->at = next;
    }
    BK_ASSERT(gone->at <= line.size);
}

/// What the delete of an area writes: a block cuts the tabs.
static put_gone put_gone_of(bk_vim_window *window, const bk_vim_region *region) {
    put_gone gone = {.kind = region->kind,
        .row_first = region->start.row,
        .row_last = region->end.row,
        .edits = 1};
    BK_ASSERT(region->start.row <= region->end.row);
    if (region->kind == BK_VIM_CHARS) {
        bk_vim_region_bytes(window, region, &gone.start, &gone.end);
        gone.rows = bk_vim_place_of(window, gone.end).row - region->start.row;
        gone.at = region->start.column;
        gone.column = bk_vim_columns_at(window, region->start);
    }
    gone.is_all = region->kind == BK_VIM_LINES && region->start.row == 0 &&
                  region->end.row == bk_vim_row_last(window);
    if (region->kind != BK_VIM_BLOCK) return gone;
    uint32_t left = 0;
    uint32_t right = 0;
    bk_vim_region_columns(window, region, &left, &right);
    gone.block = bk_vim_region_block(window, left, right);
    const uint32_t mark = bk_vim_column_byte(window, gone.row_first, left, true);
    uint32_t cursor = mark;
    for (uint32_t row = gone.row_first; row <= gone.row_last; row += 1) {
        const uint32_t used = window->vim->scratch.used;
        bk_vim_block block = gone.block;
        bk_vim_block_find(&block, bk_vim_line(window, row), BK_VIM_BLOCK_DELETE);
        bk_vim_scratch_return(&window->vim->scratch, used);
        if (block.bytes == 0) continue;
        if (row == gone.row_first) cursor = block.start + block.spaces_before;
        gone.edits += 1;
        gone.bytes += (uint64_t)block.spaces_before + block.spaces_after;
    }
    put_gone_place(window, &gone, cursor, mark);
    BK_ASSERT(gone.edits > 0);
    return gone;
}

/// Asks for all that the delete and the put need, before the first one. `text` is NULL if there is
/// nothing to put. As `put_area`, with the places that they have before.
static bool put_area_fits(bk_vim_window *window, const bk_vim_region *region, bk_vim_mode mode,
    const bk_vim_register_text *text, const bk_vim_put_how *how) {
    const uint32_t used = window->vim->scratch.used;
    const uint32_t last = bk_vim_row_last(window);
    put_gone gone = put_gone_of(window, region);
    BK_ASSERT(region->end.row <= last);
    if (text != NULL) {
        bk_vim_place at = region->start;
        bk_vim_put_how own = *how;
        own.as_lines = mode == BK_VIM_VISUAL_LINE;
        own.is_before = true;
        at.column = gone.at;
        if (mode == BK_VIM_VISUAL_LINE) { // Next to the line that takes their place.
            own.is_before = region->end.row < last;
            const uint32_t before = at.row > 0 ? at.row - 1U : 0U;
            at = (bk_vim_place){.row = own.is_before ? region->end.row + 1U : before};
        }
        put_work work = put_open(window, text, &own, at);
        work.gone = &gone;
        if (mode == BK_VIM_VISUAL_BLOCK) work.last = region->end.row;
        if (mode != BK_VIM_VISUAL_LINE) work.at = at;
        if (text->kind == BK_VIM_LINES && mode == BK_VIM_VISUAL) {
            work.splits = true;
            work.is_forward = true;
        }
        if (text->kind == BK_VIM_LINES && mode == BK_VIM_VISUAL_BLOCK && !how->is_before) {
            // Under the cursor, which may be in the first row of the block (#801).
            const uint32_t row = bk_vim_place_of(window, window->cursor).row;
            work.at = (bk_vim_place){.row = row > last ? last : row};
            work.is_forward = true;
        }
        put_make(&work);
        gone.edits += 1; // An empty line may go after it.
    }
    bk_vim_scratch_return(&window->vim->scratch, used);
    return bk_vim_room_ask(window, gone.edits, gone.bytes);
}

bool bk_vim_put_region(bk_vim_window *window, const bk_vim_region *region, bk_vim_mode mode,
    const bk_vim_put_how *how, bool keeps) {
    bk_vim_register_text text = {0};
    BK_ASSERT(bk_vim_is_visual(mode));
    BK_ASSERT(how->count > 0);
    // The delete writes the registers, so the text is taken before.
    const bk_vim_source source = bk_vim_register_source(window, how->reg, &text);
    if (source == BK_VIM_SOURCE_WAITS) return true;
    // `"_` has letters, but none of them: lines leave an empty one.
    const bool is_hole = how->reg == '_' && mode == BK_VIM_VISUAL_LINE;
    const bk_vim_register_text *put = source == BK_VIM_SOURCE_TEXT || is_hole ? &text : NULL;
    // The delete goes first, and it can only wait before it.
    if (!put_area_fits(window, region, mode, put, how)) return false;
    window->mode = BK_VIM_NORMAL;
    bk_vim_change_begin(window);
    // Undo goes where the area starts, as after its operators, if nobody typed the command.
    if (!window->change_has_edits && !window->has_typed_cursor) {
        bk_vim_place start = region->start;
        if (region->kind == BK_VIM_BLOCK) {
            start.column = bk_vim_column_byte(window, start.row, region->left, true);
        }
        window->change_cursor = bk_vim_byte_of(window, start);
    }
    const bool is_done = put_area(window, region, mode, put, how, keeps);
    bk_vim_change_end(window);
    return is_done;
}

// The text is read once, word by word, and only what goes between two of them is changed: a line
// that is well as it is has no edit. So a paragraph costs what its own text does.
#define BLK_UNSTABLE
#include "vim/wrap.h"

#include "base/assert.h"

#include "vim/comments.h"
#include "vim/edits.h"
#include "vim/last_line.h"
#include "vim/lines.h"
#include "vim/motions.h"
#include "vim/near.h"
#include "vim/operators.h"
#include "vim/options.h"
#include "vim/scratch.h"
#include "vim/structs.h"

#include <stdbool.h>
#include <stdint.h>

typedef struct wrap_work {
    bk_vim_window *window;
    bk_vim_edits edits;
    uint32_t tab_size;
    bool moves_rows;              // Some edit joins or breaks, and not only an indentation.
    bool has_comments;            // With `q` in `'formatoptions'`. Without it a sign is a word.
    bk_vim_comment_row starts[2]; // Of the last two rows that were asked. The even one is first.
    uint32_t starts_rows[2];
    uint32_t first; // The rows of the paragraph.
    uint32_t last;
    bk_vim_near line; // The row that was read last, which is read once.
    uint32_t line_row;
    bk_vim_place at;       // Where the last word ends,
    uint32_t column;       // and its column in the line that is made.
    bk_vim_text start;     // The line break, and what the next line starts with.
    uint32_t start_column; // Where its text starts.
    bool is_inside;        // Of a comment that a `*/` ends.
    uint32_t changed; // Where `. goes, or BK_VIM_NOWHERE. After a join it is the line after it.
    bool is_line_after;
    bool is_joined;   // Of this paragraph: some rows are joined,
    bool is_indented; // and its indentation is another one.
    uint32_t broken;  // Where its last line break goes, or BK_VIM_NOWHERE.
} wrap_work;

/// A word, up to the next blanks. A `)` that starts a row is of the word that ends the row before,
/// as with `J`.
typedef struct wrap_word {
    bk_vim_place end;
    uint32_t columns;
    bool closes; // It has a `*/`.
} wrap_word;

/// What goes between two words.
typedef struct wrap_gap {
    uint32_t start; // Bytes of the text.
    uint32_t end;
    uint32_t spaces; // The ones that go in if the line goes on.
    uint32_t columns;
    bool is_join; // It has the end of a row.
} wrap_gap;

static bk_vim_near *wrap_line(wrap_work *work, uint32_t row) {
    BK_ASSERT(row != BK_VIM_NOWHERE);
    if (work->line_row != row) {
        work->line = bk_vim_near_open(work->window, row);
        work->line_row = row;
    }
    BK_ASSERT(work->line.window == work->window);
    return &work->line;
}

/// What a row starts with. Without comments all that is not a blank is text.
static bk_vim_comment_row wrap_start_of(wrap_work *work, uint32_t row) {
    bk_vim_comment_row *start = &work->starts[row % 2U];
    BK_ASSERT(row <= bk_vim_row_last(work->window));
    if (work->starts_rows[row % 2U] == row) return *start;
    work->starts_rows[row % 2U] = row;
    if (work->has_comments) {
        *start = bk_vim_comment_of(work->window, row);
    } else {
        *start = (bk_vim_comment_row){.text = bk_vim_first_letter(work->window, row)};
    }
    BK_ASSERT(start->text <= bk_vim_line_size(work->window, row));
    return *start;
}

/// Whether a row is of no paragraph: without text, the end of a comment, or a sign of `nroff`.
static bool wrap_is_apart(wrap_work *work, uint32_t row) {
    const bk_vim_comment_row start = wrap_start_of(work, row);
    BK_ASSERT(row <= bk_vim_row_last(work->window));
    BK_ASSERT(work->tab_size > 0);
    if (start.sign == BK_VIM_SIGN_END) return true;
    if (start.text == bk_vim_line_size(work->window, row)) return true;
    return bk_vim_starts_paragraph(work->window, row, 0, false);
}

static bool wrap_goes_on(wrap_work *work, uint32_t row) {
    BK_ASSERT(row > 0);
    BK_ASSERT(row <= bk_vim_row_last(work->window));
    if (wrap_is_apart(work, row)) return false;
    return bk_vim_comment_follows(
        work->window, row, wrap_start_of(work, row - 1U).sign, wrap_start_of(work, row).sign);
}

/// The word that starts at a place, if it goes from a column on.
static wrap_word wrap_word_at(wrap_work *work, bk_vim_place place, uint32_t column) {
    bk_vim_near *line = wrap_line(work, place.row);
    wrap_word word = {.end = place};
    uint8_t before = 0;
    BK_ASSERT(place.column < line->size);
    while (true) {
        uint32_t at = word.end.column;
        while (at < line->size && !bk_vim_near_is_gap(line, at)) {
            const uint8_t byte = bk_vim_near_byte(line, at);
            word.closes = word.closes || (before == '*' && byte == '/');
            before = byte;
            word.columns += bk_vim_near_width(line, at, column + word.columns, work->tab_size);
            at = bk_vim_near_after(line, at);
        }
        word.end.column = at;
        if (at < line->size || word.end.row == work->last) break;
        const bk_vim_place next = {
            .row = word.end.row + 1U, .column = wrap_start_of(work, word.end.row + 1U).text};
        if (bk_vim_letter_at(work->window, next) != ')') break;
        word.end = next;
        line = wrap_line(work, next.row);
    }
    BK_ASSERT(word.end.row <= work->last);
    return word;
}

/// Goes to the end of a word. The rows that it has are joined.
static void wrap_word_take(wrap_work *work, bk_vim_place place, const wrap_word *word) {
    BK_ASSERT(place.row >= work->at.row);
    BK_ASSERT(place.row <= word->end.row);
    for (uint32_t row = place.row + 1U; row <= word->end.row; row += 1) {
        const uint32_t start = bk_vim_line_start(work->window, row);
        const uint32_t text = start + wrap_start_of(work, row).text;
        bk_vim_edits_add(&work->edits, start - 1U, text, (bk_vim_text){0});
        work->is_joined = true;
        work->moves_rows = true;
    }
    work->at = word->end;
    work->column += word->columns;
}

/// What the lines after the first one start with.
static void wrap_start_set(wrap_work *work, bool is_after_comment) {
    const bk_vim_window *window = work->window;
    const uint32_t text = wrap_start_of(work, work->first).text;
    const bk_vim_place head = {.row = work->first, .column = text};
    BK_ASSERT(work->first <= work->last);
    bk_vim_build build = bk_vim_build_open(&window->vim->scratch);
    bk_vim_build_letter(&build, '\n');
    bk_vim_comment comment = BK_VIM_COMMENT_NONE;
    if (work->has_comments) {
        comment = bk_vim_comment_next(window, is_after_comment ? work->at : head, &build);
    }
    if (comment == BK_VIM_COMMENT_NONE && window->buffer->options.indents) {
        bk_vim_indent_write(window, &build, bk_vim_indent_in(window, work->first));
    }
    work->start = bk_vim_build_text(&build);
    if (work->start.size == 0) return; // There was no room.
    work->start_column = bk_vim_text_columns(
        bk_vim_text_part(work->start, 1, work->start.size), work->tab_size);
    BK_ASSERT(work->start.bytes[0] == '\n');
}

/// The indentation of the first row, with the tabs and the spaces that the options say.
static void wrap_indent(wrap_work *work) {
    const bk_vim_window *window = work->window;
    const uint32_t start = bk_vim_line_start(window, work->first);
    const uint32_t blanks = bk_vim_first_letter(window, work->first);
    bk_vim_build build = bk_vim_build_open(&window->vim->scratch);
    BK_ASSERT(blanks < bk_vim_line_size(window, work->first));
    BK_ASSERT(work->at.column == 0);
    bk_vim_indent_write(window, &build, bk_vim_indent_in(window, work->first));
    const bk_vim_text wanted = bk_vim_build_text(&build);
    if (bk_vim_text_is(wanted, bk_vim_copy(window, start, start + blanks))) return;
    bk_vim_edits_add(&work->edits, start, start + blanks, wanted);
    work->is_indented = true;
}

/// Goes to where the first word of the paragraph starts.
static void wrap_open(wrap_work *work, uint32_t first, uint32_t last) {
    BK_ASSERT(first <= last);
    work->first = first;
    work->last = last;
    work->at = (bk_vim_place){.row = first};
    work->column = 0;
    work->is_joined = false;
    work->is_indented = false;
    work->broken = BK_VIM_NOWHERE;
    wrap_indent(work);
    wrap_start_set(work, false);
    const uint32_t text = wrap_start_of(work, first).text;
    bk_vim_near *line = wrap_line(work, first);
    while (work->at.column < text) {
        const uint32_t at = work->at.column;
        work->column += bk_vim_near_width(line, at, work->column, work->tab_size);
        work->at.column = bk_vim_near_after(line, at);
    }
    // A mark over the last blank is of its letter, and the text goes on after it.
    if (work->at.column == line->size) work->at.column = text;
    work->is_inside = text > bk_vim_first_letter(work->window, first);
    BK_ASSERT(work->at.column >= text);
}

/// What is after the last word, and where the next one starts. False if there is none.
static bool wrap_gap_next(wrap_work *work, wrap_gap *gap, bk_vim_place *next) {
    const bk_vim_window *window = work->window;
    bk_vim_near *line = wrap_line(work, work->at.row);
    uint32_t at = work->at.column;
    uint32_t column = work->column;
    BK_ASSERT(work->at.row <= work->last);
    while (at < line->size && bk_vim_near_is_gap(line, at)) {
        column += bk_vim_near_width(line, at, column, work->tab_size);
        at += 1;
    }
    *gap = (wrap_gap){.start = line->start + work->at.column, .end = line->start + at};
    *next = (bk_vim_place){.row = work->at.row, .column = at};
    if (at == line->size) {
        if (work->at.row == work->last) return false;
        *next = (bk_vim_place){
            .row = work->at.row + 1U, .column = wrap_start_of(work, work->at.row + 1U).text};
        gap->is_join = true;
        gap->end = bk_vim_byte_of(window, *next);
        gap->spaces = bk_vim_join_spaces(window, work->at.row, 0, bk_vim_letter_at(window, *next));
    }
    gap->columns = column - work->column + gap->spaces;
    BK_ASSERT(gap->start < gap->end);
    return true;
}

/// Whether a line ends at a gap already, and the next one starts as it has to.
static bool wrap_is_broken(wrap_work *work, const wrap_gap *gap, bk_vim_place next) {
    if (!gap->is_join || gap->end - gap->start != work->start.size) return false;
    BK_ASSERT(next.row > 0);
    BK_ASSERT(next.column < work->start.size);
    if (next.column + 1U != work->start.size) return false; // Blanks end the row.
    bk_vim_near *line = wrap_line(work, next.row);
    for (uint32_t at = 0; at < next.column; at += 1) {
        if (bk_vim_near_byte(line, at) != work->start.bytes[at + 1U]) return false;
    }
    return true;
}

static void wrap_break(wrap_work *work, const wrap_gap *gap, bk_vim_place next) {
    BK_ASSERT(work->start.size > 0);
    BK_ASSERT(gap->start < gap->end);
    if (!wrap_is_broken(work, gap, next)) {
        bk_vim_edits_add(&work->edits, gap->start, gap->end, work->start);
        work->moves_rows = true;
    }
    work->broken = gap->start;
    work->column = work->start_column;
}

/// The line goes on after a gap.
static void wrap_join(wrap_work *work, const wrap_gap *gap) {
    // A line that ends with a blank with a mark over it takes no other blank, and has none there.
    BK_ASSERT(gap->columns > 0 || gap->is_join);
    BK_ASSERT(gap->start < gap->end);
    work->column += gap->columns;
    if (!gap->is_join) return;
    const uint32_t end = bk_vim_line_end(work->window, work->at.row); // Its blanks stay.
    bk_vim_build build = bk_vim_build_open(&work->window->vim->scratch);
    bk_vim_build_fill(&build, ' ', gap->spaces);
    bk_vim_edits_add(&work->edits, end, gap->end, bk_vim_build_text(&build));
    work->moves_rows = true;
    work->is_joined = true;
}

/// `. as Vim leaves it: the last line break, or where the indentation changed, or the line that is
/// after the ones that were joined.
static void wrap_changed(wrap_work *work) {
    const bk_vim_window *window = work->window;
    BK_ASSERT(work->first <= work->last);
    BK_ASSERT(work->last <= bk_vim_row_last(window));
    if (work->broken != BK_VIM_NOWHERE) {
        work->changed = work->broken;
    } else if (work->is_indented) {
        work->changed = bk_vim_line_start(window, work->first);
    } else if (work->is_joined) {
        work->changed = bk_vim_line_end(window, work->last);
    } else {
        return;
    }
    work->is_line_after = work->broken == BK_VIM_NOWHERE && !work->is_indented;
}

static void wrap_paragraph(wrap_work *work, uint32_t first, uint32_t last) {
    const uint32_t width = work->window->buffer->options.text_width;
    const bk_vim_scratch *scratch = &work->window->vim->scratch;
    wrap_open(work, first, last);
    bk_vim_place next = work->at;
    wrap_word word = wrap_word_at(work, next, work->column);
    wrap_gap gap = {0};
    BK_ASSERT(width > 0);
    wrap_word_take(work, next, &word);
    // Each turn goes a word on.
    while (!scratch->is_full) {
        if (word.closes && work->is_inside) {
            work->is_inside = false;
            wrap_start_set(work, true);
            if (scratch->is_full) return;
        }
        if (!wrap_gap_next(work, &gap, &next)) break;
        word = wrap_word_at(work, next, work->column + gap.columns);
        if ((uint64_t)work->column + gap.columns + word.columns > width) {
            wrap_break(work, &gap, next);
        } else {
            wrap_join(work, &gap);
        }
        wrap_word_take(work, next, &word);
    }
    BK_ASSERT(scratch->is_full || work->at.row == last);
    wrap_changed(work);
}

/// Where an area starts: a block does in its first corner.
static bk_vim_place wrap_start(const bk_vim_window *window, const bk_vim_region *region) {
    bk_vim_place start = region->start;
    BK_ASSERT(region->start.row <= region->end.row);
    if (region->kind == BK_VIM_BLOCK) {
        start.column = bk_vim_column_byte(window, start.row, region->left, false);
    }
    return start;
}

/// The marks and the cursor, after the edits. `start` is where the area did before them, and `end`
/// where the last row ends.
static void wrap_done(const wrap_work *work, const bk_vim_region *region, bk_vim_place start,
    uint32_t cursor, uint32_t end) {
    bk_vim_window *window = work->window;
    BK_ASSERT(cursor <= bk_vim_size(window));
    BK_ASSERT(end <= bk_vim_size(window));
    window->cursor = bk_vim_byte_on_letter(window, bk_vim_place_of(window, cursor));
    bk_vim_place last = {.row = bk_vim_place_of(window, end).row};
    // A motion like `}` went to the next line, and `] is there.
    if (region->is_adjusted && last.row < bk_vim_row_last(window)) last.row += 1U;
    last.column = bk_vim_first_column(window, last.row);
    bk_vim_change_marks(window, bk_vim_byte_of(window, last), bk_vim_byte_of(window, last));
    // As in Vim, of one line `[ has the column of the cursor, and `] is before it.
    bk_vim_mark_set(window, &window->buffer->specials[BK_VIM_MARK_START],
        bk_vim_byte_of(window, bk_vim_in_line(window, start)));
    if (work->changed == BK_VIM_NOWHERE) return;
    const uint32_t changed = bk_vim_place_of(window, work->changed).row;
    window->change_mark = work->is_line_after ? bk_vim_line_next(window, changed) : work->changed;
}

/// Where the cursor is before the edits. In the sign of a row that is joined it is on its text, as
/// in Vim.
static uint32_t wrap_cursor(wrap_work *work, uint32_t cursor) {
    const bk_vim_place at = bk_vim_place_of(work->window, cursor);
    const uint32_t text = wrap_start_of(work, at.row).text;
    BK_ASSERT(work->first <= work->last);
    if (at.row <= work->first || at.row > work->last || at.column >= text) return cursor;
    if (text == bk_vim_first_letter(work->window, at.row)) return cursor;
    BK_ASSERT(work->has_comments);
    return cursor - at.column + text;
}

bool bk_vim_wrap(bk_vim_window *window, const bk_vim_region *region) {
    const uint32_t first = region->start.row;
    const uint32_t last = region->end.row;
    BK_ASSERT(first <= last);
    BK_ASSERT(window->buffer->options.text_width > 0);
    wrap_work work = {.window = window,
        .edits = bk_vim_edits_open_rows(window, first, last),
        .tab_size = bk_vim_tab_size(window),
        .has_comments = bk_vim_option_formats(window, 'q'),
        .line_row = BK_VIM_NOWHERE,
        .starts_rows = {BK_VIM_NOWHERE, BK_VIM_NOWHERE},
        .changed = BK_VIM_NOWHERE};
    uint32_t cursor = window->cursor;
    uint32_t row = first;
    while (row <= last && !window->vim->scratch.is_full) {
        if (wrap_is_apart(&work, row)) {
            row += 1;
            continue;
        }
        const uint32_t start = row;
        while (row < last && wrap_goes_on(&work, row + 1U)) row += 1;
        wrap_paragraph(&work, start, row);
        cursor = wrap_cursor(&work, cursor);
        row += 1;
    }
    if (window->vim->scratch.is_full) return false;
    work.edits.are_breaks = true;
    if (work.moves_rows) work.edits.line = BK_VIM_EDITS_OF_NONE;
    cursor = bk_vim_edits_move(&work.edits, cursor, false);
    const uint32_t end = bk_vim_edits_move(&work.edits, bk_vim_line_end(window, last), false);
    if (work.edits.count == 0) work.changed = BK_VIM_NOWHERE;
    if (work.changed != BK_VIM_NOWHERE) {
        work.changed = bk_vim_edits_move(&work.edits, work.changed, false);
    }
    const bk_vim_place start = wrap_start(window, region);
    if (!bk_vim_edits_apply(window, &work.edits)) return false;
    if (work.moves_rows) bk_vim_last_line_forget(window); // As in Vim, `U` is of one line.
    wrap_done(&work, region, start, cursor, end);
    return true;
}

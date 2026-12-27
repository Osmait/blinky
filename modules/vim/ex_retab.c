// `:retab`: the blanks that have a tab are written again, for another width of the tabs.
#define BLK_UNSTABLE
#include "base/assert.h"

#include "vim/edits.h"
#include "vim/events.h"
#include "vim/ex_parts.h"
#include "vim/letters.h"
#include "vim/lines.h"
#include "vim/near.h"
#include "vim/options.h"
#include "vim/scratch.h"
#include "vim/structs.h"

#include <stdbool.h>
#include <stddef.h>
#include <stdint.h>

typedef struct ex_retab_work {
    bk_vim_window *window;
    bk_vim_edits edits;
    uint32_t tab_before; // How wide the tabs of the text are, and the ones that are written.
    uint32_t tab_after;
    bool expands_tab;
    bool has_spaces;     // Also the blanks that have no tab.
    bool is_only_indent; // Nothing after the indentation.
    uint32_t first;      // The first line that it writes, or BK_VIM_NOWHERE.
    uint32_t same_start; // The first blanks that it writes as they were.
    uint32_t same_end;
} ex_retab_work;

/// Some blanks one after another.
typedef struct ex_retab_blanks {
    uint32_t start; // In the line.
    uint32_t end;
    uint32_t tabs;
    bool is_mixed; // There is a tab after a space.
} ex_retab_blanks;

/// The blanks from a place on. `column` is where they start, and then where they end.
static ex_retab_blanks ex_retab_read(
    bk_vim_near *line, uint32_t at, uint32_t tab_size, uint64_t *column) {
    ex_retab_blanks blanks = {.start = at, .end = at};
    BK_ASSERT(tab_size > 0);
    BK_ASSERT(at < line->size);
    // By bytes: a sign that goes over a space is not one of them, and it stays.
    while (blanks.end < line->size && bk_vim_near_is_blank(line, blanks.end)) {
        const bool is_tab = bk_vim_near_byte(line, blanks.end) == '\t';
        if (is_tab && blanks.tabs < blanks.end - at) blanks.is_mixed = true;
        blanks.tabs += is_tab ? 1U : 0U;
        *column += is_tab ? tab_size - (uint32_t)(*column % tab_size) : 1U;
        blanks.end += 1;
    }
    return blanks;
}

/// Writes them again, from the column where they start up to the one where they end.
static void ex_retab_write(ex_retab_work *work, const bk_vim_near *line,
    const ex_retab_blanks *blanks, uint64_t from, uint64_t to) {
    const uint64_t columns = to - from;
    const uint32_t tab_size = work->tab_after;
    BK_ASSERT(from < to);
    BK_ASSERT(tab_size > 0);
    if (blanks->tabs == 0 && (!work->has_spaces || columns < 2U)) return;
    // As many tabs as there are stops between both columns.
    const uint64_t tabs = work->expands_tab ? 0 : (to / tab_size) - (from / tab_size);
    const uint64_t spaces = tabs > 0 ? to % tab_size : columns;
    // Without a tab before, only if it is shorter.
    if (blanks->tabs == 0 && !work->expands_tab && tabs + spaces >= columns) return;
    const uint32_t start = line->start + blanks->start;
    if (work->first == BK_VIM_NOWHERE) work->first = line->start;
    if (!blanks->is_mixed && tabs == blanks->tabs && tabs + spaces == blanks->end - blanks->start) {
        if (work->same_start != BK_VIM_NOWHERE) return;
        work->same_start = start;
        work->same_end = line->start + blanks->end;
        return;
    }
    bk_vim_scratch *scratch = &work->window->vim->scratch;
    if (tabs + spaces > scratch->size) {
        scratch->is_full = true;
        return;
    }
    bk_vim_build build = bk_vim_build_open(scratch);
    bk_vim_build_fill(&build, '\t', (uint32_t)tabs);
    bk_vim_build_fill(&build, ' ', (uint32_t)spaces);
    bk_vim_edits_add(&work->edits, start, line->start + blanks->end, bk_vim_build_text(&build));
}

static void ex_retab_line(ex_retab_work *work, uint32_t row) {
    bk_vim_near line = bk_vim_near_open(work->window, row);
    const uint32_t tab_size = work->tab_before;
    uint64_t column = 0;
    uint32_t at = 0;
    BK_ASSERT(tab_size > 0);
    while (at < line.size && !work->window->vim->scratch.is_full) {
        if (bk_vim_near_is_blank(&line, at)) {
            const uint64_t from = column;
            const ex_retab_blanks blanks = ex_retab_read(&line, at, tab_size, &column);
            ex_retab_write(work, &line, &blanks, from, column);
            at = blanks.end;
        } else {
            column += bk_vim_near_width(&line, at, (uint32_t)(column % tab_size), tab_size);
            at = bk_vim_near_after(&line, at);
        }
        if (work->is_only_indent) return;
    }
    BK_ASSERT(at <= line.size);
}

/// `-indentonly` and the new width, which is zero if none is given.
static bool ex_retab_arguments(
    bk_vim_window *window, bk_vim_text argument, bool *is_only_indent, bk_vim_text *width) {
    static const char only[] = "-indentonly";
    const uint32_t only_size = (uint32_t)sizeof(only) - 1U;
    const bk_vim_text all = bk_vim_text_trim(argument);
    *is_only_indent = bk_vim_text_starts(all, BK_VIM_TEXT(only)) &&
                      (all.size == only_size || bk_vim_is_blank_at(all, only_size));
    *width = bk_vim_text_trim(bk_vim_text_part(all, *is_only_indent ? only_size : 0U, all.size));
    BK_ASSERT(width->size <= all.size);
    if (width->size == 0) return true;
    uint32_t at = 0;
    const bool is_less = width->bytes[0] == '-';
    if (is_less) at = 1;
    const uint32_t number = bk_vim_number_read(*width, &at);
    const bool is_number = number != BK_VIM_NOWHERE && at == width->size;
    if (is_number && is_less) {
        bk_vim_fail(window, BK_VIM_TEXT("E487: Argument must be positive"), (bk_vim_text){0});
        return false;
    }
    if (is_number && number <= BK_VIM_TAB_SIZE_MAX) {
        if (number == 0) *width = (bk_vim_text){0};
        return true;
    }
    bk_vim_fail(window, BK_VIM_TEXT("E475: Invalid argument: "), *width);
    BK_ASSERT(window->message_level == BK_VIM_FAILS);
    return false;
}

/// All the lines, or none.
static bool ex_retab_lines(ex_retab_work *work, const bk_vim_ex_range *range) {
    bk_vim_window *window = work->window;
    const bk_vim_scratch *scratch = &window->vim->scratch;
    BK_ASSERT(range->first <= range->last);
    BK_ASSERT(range->last <= bk_vim_row_last(window));
    for (uint32_t row = range->first; row <= range->last && !scratch->is_full; row += 1) {
        ex_retab_line(work, row);
    }
    if (scratch->is_full) return false;
    if (work->first == BK_VIM_NOWHERE) return true;
    if (work->edits.count == 0) {
        // Vim writes them again, and there is a step of undo.
        const bk_vim_text same = bk_vim_copy(window, work->same_start, work->same_end);
        bk_vim_edits_add(&work->edits, work->same_start, work->same_end, same);
    }
    bk_vim_change_at(window, work->first);
    return bk_vim_edits_apply(window, &work->edits);
}

bool bk_vim_ex_retab(bk_vim_window *window, const bk_vim_ex_command *command) {
    bool is_only_indent = false;
    bk_vim_text width = {0};
    BK_ASSERT(command->id == BK_VIM_EX_RETAB);
    if (!ex_retab_arguments(window, command->argument, &is_only_indent, &width)) return false;
    const uint32_t tab_size = bk_vim_tab_size(window);
    uint32_t at = 0;
    ex_retab_work work = {.window = window,
        .edits = bk_vim_edits_open(window),
        .tab_before = tab_size,
        .tab_after = width.size > 0 ? bk_vim_number_read(width, &at) : tab_size,
        .expands_tab = window->buffer->options.expands_tab,
        .has_spaces = command->has_bang,
        .is_only_indent = is_only_indent,
        .first = BK_VIM_NOWHERE,
        .same_start = BK_VIM_NOWHERE};
    const bool wants_again = window->wants_again;
    // The column is the one of before the line of `:`, also from an area, and not where it starts.
    const uint32_t row = bk_vim_place_of(window, window->cursor).row;
    if (!ex_retab_lines(&work, &command->range)) return false;
    if (width.size > 0) {
        bk_vim_option option = {0};
        const bool is_there = bk_vim_option_find(BK_VIM_TEXT("tabstop"), &option);
        BK_ASSERT(is_there);
        if (!is_there || !bk_vim_option_write(window, &option, width, BK_VIM_SCOPE_LOCAL)) {
            return false;
        }
    }
    window->cursor = bk_vim_line_start(window, row) +
                     bk_vim_column_byte(window, row, window->command_want, false);
    window->wants_again = wants_again; // `j` goes to the column of before, as after `:>`.
    BK_ASSERT(window->cursor <= bk_vim_size(window));
    return true;
}

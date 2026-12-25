#define BLK_UNSTABLE
#include "vim/indents.h"

#include "base/assert.h"

#include "blinky.h"
#include "vim/insert.h"
#include "vim/lines.h"
#include "vim/motions.h"
#include "vim/near.h"
#include "vim/operators.h"
#include "vim/scratch.h"
#include "vim/structs.h"

#include <stdbool.h>
#include <stddef.h>
#include <stdint.h>

/// False if the language says nothing of a line break there.
static bool indents_ask(const bk_vim_window *window, bk_vim_place place, uint32_t *columns) {
    const bk_vim_buffer_options *options = &window->buffer->options;
    BK_ASSERT(place.row <= bk_vim_row_last(window));
    BK_ASSERT(columns != NULL);
    if (!options->indents || !options->indents_smartly) return false;
    // A line without colours yet keeps its indentation: a key does not wait for them.
    // The sizes are the ones of `:set`, which the editor does not know.
    return blk_editor_new_line_indent(window->editor, bk_vim_byte_of(window, place),
               bk_vim_tab_size(window), bk_vim_shift_width(window), BLK_HOW_WITHOUT_TOKENS,
               columns) == BLK_OK;
}

static bk_vim_text indents_text(const bk_vim_window *window, uint32_t columns) {
    bk_vim_build build = bk_vim_build_open(&window->vim->scratch);
    BK_ASSERT(window->buffer->options.indents);
    bk_vim_indent_write(window, &build, columns);
    BK_ASSERT(build.size <= columns);
    return bk_vim_build_text(&build);
}

bk_vim_text bk_vim_indent_break(const bk_vim_window *window, bk_vim_place place) {
    uint32_t columns = 0;
    BK_ASSERT(window->buffer->options.indents);
    BK_ASSERT(place.row <= bk_vim_row_last(window));
    if (!indents_ask(window, place, &columns)) return bk_vim_insert_indent(window, place);
    return indents_text(window, columns);
}

bk_vim_text bk_vim_indent_above(const bk_vim_window *window, uint32_t row) {
    BK_ASSERT(window->buffer->options.indents);
    BK_ASSERT(row <= bk_vim_row_last(window));
    uint32_t columns = 0;
    if (row > 0) {
        const uint32_t size = bk_vim_line_size(window, row - 1U);
        const bk_vim_place end = {.row = row - 1U, .column = size};
        if (size > 0 && indents_ask(window, end, &columns)) return indents_text(window, columns);
    }
    const bk_vim_place whole = {.row = row, .column = bk_vim_line_size(window, row)};
    return bk_vim_insert_indent(window, whole);
}

/// The bracket that a letter closes, or zero.
static uint32_t indents_opening(uint32_t letter) {
    BK_ASSERT(letter != '(');
    BK_ASSERT(letter != '{');
    if (letter == ')') return '(';
    if (letter == ']') return '[';
    return letter == '}' ? '{' : 0;
}

bool bk_vim_indent_closes(const bk_vim_window *window, uint32_t letter, uint32_t *columns) {
    BK_ASSERT(columns != NULL);
    if (letter != ')' && letter != ']' && letter != '}') return false;
    if (!window->buffer->options.indents_smartly) return false;
    const uint32_t opening = indents_opening(letter);
    BK_ASSERT(opening != 0);
    const bk_vim_place at = bk_vim_place_of(window, window->cursor);
    bk_vim_near line = bk_vim_near_open(window, at.row);
    if (at.column == 0 || bk_vim_near_blanks(&line) < at.column) return false;
    // The search may need more room than there is. The letter goes in all the same.
    bk_vim_scratch *scratch = &window->vim->scratch;
    const uint32_t used = scratch->used;
    const bool was_full = scratch->is_full;
    bk_vim_place place = at;
    const bool is_found = bk_vim_find_bracket_near(window, &place, opening, letter);
    bk_vim_scratch_return(scratch, used);
    scratch->is_full = was_full;
    if (!is_found || place.row == at.row) return false;
    // Only where a line after that bracket has an indentation of the language: not in a string, nor
    // in a text without rules.
    uint32_t inside = 0;
    if (!indents_ask(
            window, (bk_vim_place){.row = place.row, .column = place.column + 1U}, &inside)) {
        return false;
    }
    *columns = bk_vim_indent_in(window, place.row);
    return true;
}

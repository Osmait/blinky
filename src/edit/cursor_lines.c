#include "edit/cursor_lines.h"

#include "base/assert.h"
#include "base/units.h"
#include "edit/cursor.h"
#include "edit/cursors.h"
#include "edit/editor.h"
#include "edit/moves.h"

#include <stdbool.h>
#include <stdint.h>

static void lines_empty(bk_cursors *cursors, bk_spot spot) {
    BK_ASSERT(cursors->next_count <= cursors->count_max);
    bk_cursors_next_add(cursors, bk_cursor_of((bk_selection){.anchor = spot, .place = spot}));
    BK_ASSERT(cursors->next_count > 0);
}

// How many of so many lines get a cursor. The rest are only counted: a text has more lines than
// anybody wants to go over.
static uint32_t lines_fit(bk_cursors *cursors, uint32_t lines) {
    BK_ASSERT(cursors->next_count <= cursors->count_max);
    const uint32_t room = cursors->count_max - cursors->next_count;
    if (lines <= room) return lines;
    const uint32_t dropped = lines - room;
    BK_ASSERT(dropped > 0);
    const bool is_over = cursors->next_dropped > UINT32_MAX - dropped;
    cursors->next_dropped = is_over ? UINT32_MAX : cursors->next_dropped + dropped;
    return room;
}

// `InsertCursorAtEndOfEachLineSelected`: a cursor at the end of each line of the selections, and
// where each one ends, unless that is the start of a line.
static void lines_ends(bk_cursors *cursors, const bk_moves *moves) {
    BK_ASSERT(cursors->next_count == 0);
    for (uint32_t index = 0; index < cursors->count; index += 1) {
        const bk_selection selection = bk_cursor_selection(&cursors->cursors[index]);
        if (bk_selection_is_empty(&selection)) continue;
        const uint32_t first = bk_selection_first(&selection).line.at;
        const bk_spot last = bk_selection_last(&selection);
        BK_ASSERT(first <= last.line.at);
        const uint32_t count = lines_fit(cursors, last.line.at - first);
        for (uint32_t line = first; line < first + count; line += 1) {
            const bk_line at = {line};
            const uint32_t end = bk_moves_line_bytes(moves, at);
            lines_empty(cursors, (bk_spot){.line = at, .column = end});
        }
        if (last.column > 0 && lines_fit(cursors, 1) == 1U) lines_empty(cursors, last);
    }
}

// `InsertCursorAtEndOfLineSelected` and `InsertCursorAtTopOfLineSelected`: the columns of the main
// selection, in every line from its first one to an end of the text.
static void lines_to_end(bk_cursors *cursors, const bk_moves *moves, bool is_up) {
    const bk_selection main = bk_cursor_selection(&cursors->cursors[0]);
    const bk_spot first = bk_selection_first(&main);
    const bk_spot last = bk_selection_last(&main);
    const uint32_t start = bk_moves_units(moves, first);
    const uint32_t end = bk_moves_units(moves, last);
    const uint32_t lines = bk_moves_line_count(moves);
    BK_ASSERT(first.line.at < lines);
    BK_ASSERT(cursors->next_count == 0);
    const uint32_t count = lines_fit(cursors, is_up ? first.line.at + 1U : lines - first.line.at);
    for (uint32_t step = 0; step < count; step += 1) {
        const bk_line line = {is_up ? first.line.at - step : first.line.at + step};
        bk_selection selection = {
            .anchor = {.line = line, .column = bk_moves_column_of_units(moves, line, start)},
            .place = {.line = line, .column = bk_moves_column_of_units(moves, line, end)}};
        // In another line those columns may be inside of a letter.
        if (step > 0 || first.line.at < last.line.at) {
            selection.anchor = bk_moves_whole_spot(moves, selection.anchor);
            selection.place = bk_moves_whole_spot(moves, selection.place);
        }
        bk_cursors_next_add(cursors, bk_cursor_of(selection));
    }
}

void bk_cursor_lines_do(bk_cursors *cursors, const bk_moves *moves, bk_do_kind kind) {
    BK_ASSERT(kind >= BK_DO_ADD_LINE_ENDS);
    BK_ASSERT(kind <= BK_DO_PREVIOUS_CURSOR);
    BK_ASSERT(cursors->count > 0);
    if (kind == BK_DO_ADD_LINE_ENDS) {
        lines_ends(cursors, moves);
    } else if (kind == BK_DO_ADD_TO_BOTTOM || kind == BK_DO_ADD_TO_TOP) {
        lines_to_end(cursors, moves, kind == BK_DO_ADD_TO_TOP);
    }
    if (cursors->next_count > 0) return;
    // The main cursor is the first one, so to go to another one is to turn the list.
    uint32_t from = kind == BK_DO_NEXT_CURSOR ? 1U : 0;
    if (kind == BK_DO_PREVIOUS_CURSOR) from = cursors->count - 1U;
    for (uint32_t step = 0; step < cursors->count; step += 1) {
        const uint32_t index = from + step;
        const bool is_past = index >= cursors->count;
        bk_cursors_next_add(cursors, cursors->cursors[is_past ? index - cursors->count : index]);
    }
}

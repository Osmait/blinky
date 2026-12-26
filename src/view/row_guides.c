#include "view/row_guides.h"

#include "base/assert.h"
#include "base/units.h"
#include "blinky.h"
#include "edit/rows.h"
#include "language/bracket_guides.h"
#include "language/guides.h"
#include "rules/grammar.h"
#include "view/projection.h"
#include "view/row_order.h"
#include "view/row_text.h"

#include <stdbool.h>
#include <stddef.h>
#include <stdint.h>

#define MEASURE_ROUNDS_MAX 4U // As a frame.

typedef struct row_guides_work {
    const bk_row_guides_source *source;
    bk_row_guides_room *room;
    bk_row_guides *guides;
    bk_guide_active active; // `level` is zero for none.
    uint32_t active_above;  // The line that is seen above, if its first one is hidden.
    // Of the row that is made: where its last guide starts, and where all of it ends.
    bk_row_near near;
    uint64_t row_width;
    bool has_row_width;
} row_guides_work;

// Some lines in a row that are seen, and their rows.
typedef struct row_guides_group {
    uint32_t line_first;
    uint32_t line_last;
    uint32_t row_first;
    uint32_t row_end;
} row_guides_group;

// A row, and what is known of it.
typedef struct row_guides_row {
    bk_view_row view;
    bk_row_letters letters;
    bool has_brackets;         // Some of its guides are of brackets.
    uint32_t end;              // After the last guide of its line, in the room.
    const bk_row_order *order; // NULL if its letters are where the text says.
    bool is_from_right;
} row_guides_row;

// False if it is too far to the right, and so are the ones after it. In a row in two directions the
// ones after it may be anywhere.
static bool row_guides_add(
    row_guides_work *work, const row_guides_row *row, const bk_row_guide *guide) {
    bk_row_guides *guides = work->guides;
    BK_ASSERT(guides->count <= guides->max);
    BK_ASSERT(guide->row >= work->source->row_first);
    if (guide->x > work->source->width_max) return row->order != NULL;
    if (guides->count == guides->max) {
        guides->has_more = true;
        return false;
    }
    guides->guides[guides->count] = *guide;
    guides->count += 1;
    return true;
}

static uint32_t row_guides_row_of(row_guides_work *work, uint32_t place) {
    BK_ASSERT(place != BK_INDEX_NONE);
    BK_ASSERT(work->source->projection != NULL);
    return bk_projection_place_of(work->source->projection, (bk_byte){place}, BK_AFFINITY_NONE).row;
}

// How far to the right a place of the row is. The guides come by where they start, so each one is
// measured from the start of the one before.
static uint64_t row_guides_x(
    row_guides_work *work, const row_guides_row *row, uint32_t place, bool is_start) {
    const bk_view_place at = bk_projection_place_of(
        work->source->projection, (bk_byte){place}, BK_AFFINITY_NONE);
    BK_ASSERT(at.row == row->view.row);
    const uint32_t bytes = at.at < row->letters.bytes ? at.at : row->letters.bytes;
    BK_ASSERT(bytes <= row->view.bytes);
    bool *is_rough = &work->guides->is_rough;
    bk_row_near near = work->near;
    const uint64_t x = row->order != NULL
                           ? bk_row_order_x_near(row->order, bytes, &near, is_rough)
                           : bk_row_width_near(&row->letters, bytes, &near, is_rough);
    if (is_start) work->near = near;
    return x;
}

// Where the row ends, which is measured once.
static uint64_t row_guides_width(row_guides_work *work, const row_guides_row *row) {
    BK_ASSERT(row->letters.bytes <= row->view.bytes);
    if (row->order != NULL) return row->is_from_right ? row->order->left : row->order->right;
    if (work->has_row_width) return work->row_width;
    work->row_width = bk_row_width(&row->letters, &work->guides->is_rough);
    work->has_row_width = true;
    BK_ASSERT(work->row_width >= row->view.start_width);
    return work->row_width;
}

// Where the row starts.
static uint64_t row_guides_start(row_guides_work *work, const row_guides_row *row) {
    BK_ASSERT(row->letters.bytes <= row->view.bytes);
    if (row->order != NULL) return row->is_from_right ? row->order->right : row->order->left;
    const uint64_t start = bk_row_width_before(&row->letters, 0, &work->guides->is_rough);
    BK_ASSERT(start == row->view.start_width);
    return start;
}

// A column of the line, from its right side if it goes to the left.
static uint64_t row_guides_column(
    const row_guides_work *work, const row_guides_row *row, uint32_t visible) {
    BK_ASSERT(visible > 0);
    BK_ASSERT(work->source->units_narrow > 0);
    const uint64_t width = (uint64_t)(visible - 1U) * work->source->units_narrow;
    if (!row->is_from_right) return width;
    const uint64_t right = row->order->right + row->view.start_width;
    return right > width ? right - width : 0;
}

// A guide of a pair, as it is in one of the rows of its line. False if it is not there.
static bool row_guides_bracket(row_guides_work *work, const row_guides_row *row,
    const bk_bracket_guide *guide, bk_row_guide *made) {
    const uint32_t at = row->view.row;
    BK_ASSERT(guide->line == row->view.line);
    BK_ASSERT(guide->is_across || guide->visible > 0);
    if (guide->after != BK_INDEX_NONE && row_guides_row_of(work, guide->after) >= at) return false;
    if (guide->before != BK_INDEX_NONE && row_guides_row_of(work, guide->before) < at) return false;
    *made = (bk_row_guide){.row = at,
        .kind = BLK_GUIDE_PAIR,
        .level = guide->level,
        .is_active = guide->is_active ? 1U : 0U,
        .width = work->source->units_narrow};
    if (guide->visible > 0) made->x = row_guides_column(work, row, guide->visible);
    if (!guide->is_across) return true;
    made->kind = guide->is_top ? BLK_GUIDE_TOP : BLK_GUIDE_BOTTOM;
    if (guide->visible == 0) {
        const uint32_t from = row_guides_row_of(work, guide->from);
        if (from > at) return false;
        made->x = from == at ? row_guides_x(work, row, guide->from, true)
                             : row_guides_start(work, row);
    }
    const uint32_t to = row_guides_row_of(work, guide->to);
    if (to < at || (to > at && guide->visible > 0)) return false;
    const uint64_t end = to == at ? row_guides_x(work, row, guide->to, false)
                                  : row_guides_width(work, row);
    if (row->order != NULL && end < made->x) {
        made->width = made->x - end;
        made->x = end;
        return true;
    }
    made->width = end > made->x ? end - made->x : 0;
    return true;
}

// Whether a guide of the indentation is the one of the cursor.
static bool row_guides_is_active(
    const row_guides_work *work, const row_guides_row *row, uint32_t level) {
    BK_ASSERT(level > 0);
    BK_ASSERT(work->active.level == 0 || work->active.start_line <= work->active.end_line);
    if (level != work->active.level) return false;
    if (row->has_brackets && !work->source->highlights_both) return false;
    if (row->view.line > work->active.end_line) return false;
    if (row->view.line >= work->active.start_line) return true;
    // Its first lines are hidden, and then it starts in the row above them, which may be blank.
    return row->view.line == work->active_above && row->view.is_last;
}

// Whether some guide of brackets is in the row. `*end` is after the last one of its line.
static bool row_guides_has_some(
    row_guides_work *work, const row_guides_row *row, uint32_t first, uint32_t *end) {
    const bk_bracket_found_guides *brackets = &work->room->brackets;
    BK_ASSERT(first <= brackets->count);
    BK_ASSERT(end != NULL);
    bk_row_guide made;
    bool has_some = false;
    uint32_t at = first;
    while (at < brackets->count && brackets->guides[at].line == row->view.line) {
        // The others are only counted: with thousands in a line, measuring each one is slow.
        if (!has_some) has_some = row_guides_bracket(work, row, &brackets->guides[at], &made);
        at += 1;
    }
    *end = at;
    return has_some;
}

// The guides of brackets of a row, from `next` on, up to a column. `*is_taken` if there is one down
// that column, and then the one of the indentation is not painted. False if the row has no more.
static bool row_guides_before(row_guides_work *work, const row_guides_row *row, uint32_t visible,
    uint32_t *next, bool *is_taken) {
    const bk_bracket_found_guides *brackets = &work->room->brackets;
    BK_ASSERT(visible > 0);
    BK_ASSERT(row->end <= brackets->count);
    *is_taken = false;
    while (*next < row->end && brackets->guides[*next].visible <= visible) {
        const bk_bracket_guide *guide = &brackets->guides[*next];
        bk_row_guide made;
        const bool is_there = row_guides_bracket(work, row, guide, &made);
        if (is_there && guide->visible == visible) {
            *is_taken = !guide->is_across;
            return true;
        }
        if (is_there && !row_guides_add(work, row, &made)) return false;
        *next += 1;
    }
    return true;
}

// Both kinds in one row, by their column. The ones of its line are in the room from `first` on.
static void row_guides_merge(
    row_guides_work *work, row_guides_row *row, uint32_t first, uint32_t levels) {
    const bk_bracket_found_guides *brackets = &work->room->brackets;
    BK_ASSERT(first <= brackets->count);
    BK_ASSERT(work->source->indent_size > 0);
    row->has_brackets = row_guides_has_some(work, row, first, &row->end);
    uint32_t next = first;
    for (uint32_t level = 1; level <= levels; level += 1) {
        const uint32_t visible = ((level - 1U) * work->source->indent_size) + 1U;
        bool is_taken = false;
        if (!row_guides_before(work, row, visible, &next, &is_taken)) return;
        if (is_taken) continue;
        const bk_row_guide indent = {.row = row->view.row,
            .kind = BLK_GUIDE_INDENT,
            .level = level - 1U,
            .is_active = row_guides_is_active(work, row, level) ? 1U : 0U,
            .x = row_guides_column(work, row, visible),
            .width = work->source->units_narrow};
        if (!row_guides_add(work, row, &indent)) return;
    }
    for (; next < row->end; next += 1) {
        bk_row_guide made;
        if (!row_guides_bracket(work, row, &brackets->guides[next], &made)) continue;
        if (!row_guides_add(work, row, &made)) return;
    }
}

// The next lines that are together, without any hidden one between them.
static row_guides_group row_guides_group_next(const bk_row_guides_source *source, uint32_t row) {
    const uint32_t end = source->row_first + source->rows_count;
    BK_ASSERT(row >= source->row_first);
    BK_ASSERT(row < end);
    const uint32_t line = bk_projection_row(source->projection, row).line;
    row_guides_group group = {
        .line_first = line, .line_last = line, .row_first = row, .row_end = row + 1U};
    while (group.row_end < end) {
        const uint32_t next = bk_projection_row(source->projection, group.row_end).line;
        if (next > group.line_last + 1U) break;
        group.line_last = next;
        group.row_end += 1;
    }
    return group;
}

// The guides of the lines of a group, in the room.
static void row_guides_read(row_guides_work *work, const row_guides_group *group) {
    const bk_row_guides_source *source = work->source;
    bk_row_guides_room *room = work->room;
    const uint32_t lines = group->line_last - group->line_first + 1U;
    BK_ASSERT(group->line_first <= group->line_last);
    BK_ASSERT(lines <= room->levels_max);
    room->brackets.count = 0;
    if (source->pairs != NULL) {
        // The last line that is asked has no guide of the pairs that go on after it, so one more
        // is.
        const uint32_t after = group->line_last + 1U;
        const bk_bracket_guides_options options = {.line_first = group->line_first,
            .line_last = after < source->pairs->lines ? after : group->line_last,
            .active = source->cursor,
            .has_inactive = source->has_inactive,
            .highlights_active = source->highlights_pair,
            .across = source->across,
            .by_kind = source->by_kind};
        bk_bracket_guides(source->pairs, &options, &room->pairs, &room->brackets);
        if (room->brackets.has_more) work->guides->has_more = true;
    }
    if (source->indents == NULL) return;
    if (!bk_guides_of_lines(
            source->indents, source->indent_size, group->line_first, lines, room->levels)) {
        work->guides->is_guess = true;
    }
}

static void row_guides_group_add(row_guides_work *work, const row_guides_group *group) {
    const bk_row_guides_source *source = work->source;
    bk_row_guides_room *room = work->room;
    uint32_t first = 0;
    BK_ASSERT(group->row_first < group->row_end);
    BK_ASSERT(source->rows_count > 0);
    for (uint32_t at = group->row_first; at < group->row_end; at += 1) {
        row_guides_row row = {.view = bk_projection_row(source->projection, at)};
        const uint32_t bytes = bk_row_text_copy(
            source->projection, &row.view, room->text, room->text_bytes_max);
        row.letters = (bk_row_letters){
            .projection = source->projection, .row = &row.view, .text = room->text, .bytes = bytes};
        bk_row_order *order = source->order;
        if (order != NULL && bk_row_order_open(order, &row.view, &work->guides->is_rough)) {
            row.order = order;
            row.is_from_right = bk_row_order_is_from_right(order);
        }
        work->near = (bk_row_near){.is_there = false};
        work->has_row_width = false;
        while (first < room->brackets.count && room->brackets.guides[first].line < row.view.line) {
            first += 1;
        }
        uint32_t levels = 0;
        if (source->indents != NULL) levels = room->levels[row.view.line - group->line_first];
        // A row that starts where its line does, after the first one, would have them on its text.
        if (row.view.row_in_line > 0 && row.view.start_width == 0) levels = 0;
        row_guides_merge(work, &row, first, levels);
    }
}

// The guide that goes along the lines around the cursor.
static void row_guides_active_find(row_guides_work *work) {
    const bk_row_guides_source *source = work->source;
    bk_projection *projection = source->projection;
    if (source->indents == NULL || !source->highlights_indent) return;
    const uint32_t rows = bk_projection_rows(projection);
    const uint32_t end = source->row_first + source->rows_count;
    BK_ASSERT(end <= rows);
    BK_ASSERT(source->rows_count > 0);
    const bk_guides_around around = {.line = source->cursor_line,
        .first_line = bk_projection_row(projection, source->row_first).line,
        .last_line = bk_projection_row(projection, end < rows ? end : rows - 1U).line};
    work->active = bk_guides_active(source->indents, source->indent_size, &around);
    if (!work->active.is_complete) work->guides->is_guess = true;
    work->active_above = UINT32_MAX;
    const uint32_t start = work->active.start_line;
    if (work->active.level > 0 && !bk_projection_is_seen(projection, (bk_line){start})) {
        work->active_above = bk_projection_line_seen(projection, start, true);
    }
}

// Measures the lines of the rows and of the next one, until measuring one does not move the others.
// False if they still move.
static bool row_guides_measure(const bk_row_guides_source *source, bk_row_guides_source *settled) {
    bk_projection *projection = source->projection;
    *settled = *source;
    BK_ASSERT(source->rows_count > 0);
    bk_settling settling = {.turns = 0};
    while (bk_projection_is_moving(projection, &settling)) {
        if (settling.turns > MEASURE_ROUNDS_MAX) return false;
        const uint32_t rows = bk_projection_rows(projection);
        settled->row_first = source->row_first < rows ? source->row_first : rows - 1U;
        const uint32_t left = rows - settled->row_first;
        settled->rows_count = source->rows_count < left ? source->rows_count : left;
        const uint32_t end = settled->row_first + settled->rows_count;
        for (uint32_t row = settled->row_first; row <= end; row += 1) {
            if (row < bk_projection_rows(projection)) (void)bk_projection_row(projection, row);
        }
    }
    BK_ASSERT(settled->rows_count > 0);
    return true;
}

void bk_row_guides_find(
    const bk_row_guides_source *source, bk_row_guides_room *room, bk_row_guides *guides) {
    BK_ASSERT(source->indent_size > 0);
    BK_ASSERT(source->rows_count <= room->levels_max);
    guides->count = 0;
    guides->has_more = false;
    guides->is_guess = false;
    guides->is_rough = false;
    bk_row_guides_source settled;
    if (!row_guides_measure(source, &settled)) {
        guides->is_guess = true;
        return;
    }
    const uint32_t end = settled.row_first + settled.rows_count;
    row_guides_work work = {.source = &settled, .room = room, .guides = guides};
    row_guides_active_find(&work);
    for (uint32_t row = settled.row_first; row < end;) {
        const row_guides_group group = row_guides_group_next(&settled, row);
        row_guides_read(&work, &group);
        row_guides_group_add(&work, &group);
        BK_ASSERT(group.row_end > row);
        row = group.row_end;
    }
    if (bk_projection_is_rough(source->projection)) guides->is_rough = true;
    BK_ASSERT(guides->count <= guides->max);
}

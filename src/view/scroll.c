#include "view/scroll.h"

#include "base/arena.h"
#include "base/assert.h"
#include "base/result.h"
#include "base/seen.h"
#include "base/units.h"
#include "edit/rows.h"
#include "text/blocks.h"
#include "text/document.h"
#include "text/followers.h"
#include "text/marks.h"
#include "text/reader.h"
#include "view/heights.h"
#include "view/projection.h"
#include "view/spans.h"
#include "view/vertical.h"

#include <stdbool.h>
#include <stddef.h>
#include <stdint.h>

// Monaco computes with fractions: a half, a fifth, and the middle of two halves. All of them are
// whole numbers in parts of a pixel as these.
#define PARTS 20
// Nothing is so high, and with it nothing wraps around.
#define TOP_MAX (UINT64_C(1) << 49U)
#define NO_ROW UINT32_MAX

bk_scroll bk_scroll_create(bk_arena *arena) {
    BK_ASSERT(arena != NULL);
    const bk_scroll scroll = {.marks = bk_marks_create(arena, 1), .is_at_start = true};
    BK_ASSERT(scroll.marks.count_max == 1);
    return scroll;
}

static void options_check(const bk_scroll_options *options) {
    BK_ASSERT(options->width <= BK_HEIGHT_MAX);
    BK_ASSERT(options->height <= BK_HEIGHT_MAX);
    BK_ASSERT(options->space_top <= BK_HEIGHT_MAX);
    BK_ASSERT(options->space_bottom <= BK_HEIGHT_MAX);
    BK_ASSERT(options->bar_width <= BK_HEIGHT_MAX);
    BK_ASSERT(options->bar_height <= BK_HEIGHT_MAX);
    BK_ASSERT(options->space_right <= BK_HEIGHT_MAX);
    BK_ASSERT(options->rows_around <= BK_HEIGHT_MAX);
}

static void top_mark_set(bk_scroll *scroll, uint32_t place) {
    scroll->seen_height = 0;
    bk_marks_clear(&scroll->marks);
    const bk_mark_options options = {.range = {.start = place, .end = place}};
    const bk_result result = bk_marks_add(&scroll->marks, &options, &scroll->mark);
    BK_ASSERT(result == BK_OK);
    BK_ASSERT(scroll->marks.count == 1);
}

void bk_scroll_attach(
    bk_scroll *scroll, bk_projection *projection, const bk_scroll_options *options) {
    BK_ASSERT(scroll->projection == NULL);
    BK_ASSERT(projection->document != NULL);
    options_check(options);
    const bk_follower follower = bk_marks_follower(&scroll->marks);
    bk_projection_over_add(projection, &follower);
    scroll->projection = projection;
    scroll->options = *options;
    scroll->from_row = 0;
    scroll->left = 0;
    scroll->widest = 0;
    scroll->is_at_start = true;
    top_mark_set(scroll, 0);
}

void bk_scroll_detach(bk_scroll *scroll) {
    BK_ASSERT(scroll->projection != NULL);
    BK_ASSERT(scroll->projection->document != NULL);
    bk_marks_clear(&scroll->marks);
    bk_projection_over_remove(scroll->projection, &scroll->marks);
    scroll->projection = NULL;
}

void bk_scroll_options_set(bk_scroll *scroll, const bk_scroll_options *options) {
    BK_ASSERT(scroll->projection != NULL);
    options_check(options);
    scroll->options = *options;
    scroll->seen_height = 0;
}

void bk_scroll_widest_set(bk_scroll *scroll, uint32_t widest) {
    BK_ASSERT(scroll->projection != NULL);
    BK_ASSERT(widest <= UINT32_MAX / 2U);
    // The bar of below may come or go, and the end of the text with it.
    if (widest != scroll->widest) scroll->seen_height = 0;
    scroll->widest = widest;
}

// The size of everything
// ---------------------------------------------------------------------------

static uint32_t content_width(const bk_scroll *scroll) {
    const bk_scroll_options *options = &scroll->options;
    BK_ASSERT(scroll->projection != NULL);
    BK_ASSERT(scroll->widest <= UINT32_MAX / 2U);
    if (options->is_cut_at_width) return scroll->widest;
    const uint32_t width = scroll->widest + options->space_right + options->bar_width;
    const uint32_t zones = scroll->projection->heights.zones_width;
    return width > zones ? width : zones;
}

uint32_t bk_scroll_width(const bk_scroll *scroll) {
    const uint32_t width = content_width(scroll);
    BK_ASSERT(scroll->options.width <= BK_HEIGHT_MAX);
    BK_ASSERT(width >= scroll->widest);
    return width > scroll->options.width ? width : scroll->options.width;
}

uint64_t bk_scroll_height(const bk_scroll *scroll) {
    const bk_scroll_options *options = &scroll->options;
    const uint32_t row_height = scroll->projection->row_height;
    BK_ASSERT(row_height > 0);
    uint64_t height = bk_vertical_height(scroll->projection);
    BK_ASSERT(height < TOP_MAX);
    height += (uint64_t)options->space_top + options->space_bottom;
    if (options->is_past_end) {
        const uint32_t kept = row_height + options->space_bottom;
        height += options->height > kept ? options->height - kept : 0;
    } else if (content_width(scroll) > options->width) {
        height += options->bar_height;
    }
    return height > options->height ? height : options->height;
}

uint32_t bk_scroll_left(const bk_scroll *scroll) {
    const uint32_t left_max = bk_scroll_width(scroll) - scroll->options.width;
    BK_ASSERT(scroll->projection != NULL);
    BK_ASSERT(left_max <= UINT32_MAX - scroll->options.width);
    return scroll->left < left_max ? (uint32_t)scroll->left : left_max;
}

void bk_scroll_left_set(bk_scroll *scroll, uint64_t left) {
    BK_ASSERT(scroll->projection != NULL);
    BK_ASSERT(scroll->options.width <= BK_HEIGHT_MAX);
    scroll->left = left;
}

// The top
// ------------------------------------------------------------------------------------------

static uint64_t top_max(const bk_scroll *scroll) {
    const uint64_t height = bk_scroll_height(scroll);
    BK_ASSERT(height >= scroll->options.height);
    BK_ASSERT(height < TOP_MAX);
    return height - scroll->options.height;
}

static bk_box row_box_near(const bk_scroll *scroll, uint32_t row, bk_span *span) {
    bk_box box = bk_vertical_row_near(scroll->projection, row, span);
    BK_ASSERT(box.height > 0);
    BK_ASSERT(box.top < TOP_MAX);
    box.top += scroll->options.space_top;
    return box;
}

// Where a place of the text is. It measures its line. Gives its row.
static uint32_t asked_box(const bk_scroll *scroll, const bk_vertical_asked *asked, bk_box *box) {
    BK_ASSERT(scroll->projection != NULL);
    const bk_view_place found = bk_vertical_place(scroll->projection, asked, box);
    BK_ASSERT(box->height > 0);
    BK_ASSERT(box->top < TOP_MAX);
    box->top += scroll->options.space_top;
    return found.row;
}

static uint32_t place_box(const bk_scroll *scroll, uint32_t place, bk_box *box) {
    BK_ASSERT(scroll->marks.count == 1);
    const bk_vertical_asked asked = {.place = {place}, .affinity = BK_AFFINITY_RIGHT};
    const uint32_t row = asked_box(scroll, &asked, box);
    BK_ASSERT(row < bk_projection_rows(scroll->projection));
    return row;
}

typedef struct scroll_asked {
    int64_t top;  // As it was asked, which may be before the start or past the end.
    uint32_t row; // The one of the place that stays, or `NO_ROW` at the start.
} scroll_asked;

static scroll_asked top_asked(const bk_scroll *scroll) {
    BK_ASSERT(scroll->projection != NULL);
    BK_ASSERT(scroll->marks.count == 1);
    if (scroll->is_at_start) return (scroll_asked){.row = NO_ROW};
    const bk_mark_range range = bk_marks_range(&scroll->marks, scroll->mark);
    bk_box box;
    const uint32_t row = place_box(scroll, range.start, &box);
    return (scroll_asked){.top = (int64_t)box.top + scroll->from_row, .row = row};
}

static uint64_t top_inside(const bk_scroll *scroll, int64_t asked) {
    const uint64_t end = top_max(scroll);
    BK_ASSERT(asked <= (int64_t)(2U * TOP_MAX));
    BK_ASSERT(end < TOP_MAX);
    if (asked < 0) return 0;
    return (uint64_t)asked < end ? (uint64_t)asked : end;
}

uint64_t bk_scroll_top(bk_scroll *scroll) {
    const uint64_t top = top_inside(scroll, top_asked(scroll).top);
    BK_ASSERT(top < TOP_MAX);
    BK_ASSERT(scroll->projection != NULL);
    return top;
}

// The screen starts at `top`, and what stays there is a place of the text.
static void place_keep(bk_scroll *scroll, uint32_t place, int64_t top) {
    top_mark_set(scroll, place);
    scroll->is_at_start = top <= 0;
    bk_box box;
    (void)place_box(scroll, place, &box);
    scroll->from_row = top - (int64_t)box.top;
    BK_ASSERT(scroll->from_row <= (int64_t)TOP_MAX);
    BK_ASSERT(scroll->from_row >= -(int64_t)TOP_MAX);
}

static uint64_t without_space(const bk_scroll *scroll, uint64_t top) {
    const uint32_t space = scroll->options.space_top;
    BK_ASSERT(top <= TOP_MAX);
    BK_ASSERT(space <= BK_HEIGHT_MAX);
    return top > space ? top - space : 0;
}

static void row_keep(bk_scroll *scroll, uint32_t row, uint64_t top) {
    BK_ASSERT(row < bk_projection_rows(scroll->projection));
    BK_ASSERT(top <= TOP_MAX);
    const bk_view_place place = {.row = row, .at = 0};
    place_keep(scroll, bk_projection_text_at(scroll->projection, place).at, (int64_t)top);
}

void bk_scroll_top_set(bk_scroll *scroll, uint64_t top) {
    BK_ASSERT(scroll->projection != NULL);
    const uint64_t asked = top < TOP_MAX ? top : TOP_MAX;
    const uint64_t end = top_max(scroll);
    const uint64_t seen = without_space(scroll, asked < end ? asked : end);
    const uint32_t row = bk_vertical_at(scroll->projection, seen).row;
    BK_ASSERT(row < bk_projection_rows(scroll->projection));
    row_keep(scroll, row, asked);
}

bk_scroll_state bk_scroll_state_get(const bk_scroll *scroll) {
    BK_ASSERT(scroll->projection != NULL);
    BK_ASSERT(scroll->marks.count == 1);
    return (bk_scroll_state){.place = bk_marks_range(&scroll->marks, scroll->mark).start,
        .from_row = scroll->from_row,
        .left = scroll->left,
        .widest = scroll->widest,
        .is_at_start = scroll->is_at_start};
}

void bk_scroll_state_set(bk_scroll *scroll, const bk_scroll_state *state) {
    BK_ASSERT(scroll->projection != NULL);
    BK_ASSERT(state->widest <= UINT32_MAX / 2U);
    top_mark_set(scroll, state->place);
    scroll->from_row = state->from_row;
    scroll->left = state->left;
    scroll->widest = state->widest;
    scroll->is_at_start = state->is_at_start;
}

// The window
// ---------------------------------------------------------------------------------------

// Going down from a row that is measured, nothing that was seen moves.
static bk_scroll_window window_from(const bk_scroll *scroll, uint64_t top, uint32_t first) {
    const uint64_t bottom = top + scroll->options.height;
    const uint64_t middle = top + (scroll->options.height / 2U);
    // Only rows after the last one are asked for, and measuring them does not move it.
    bk_span span = {.lines = 0};
    bk_box box = row_box_near(scroll, first, &span);
    bk_scroll_window window = {.top = top, .first = first, .last = first, .first_whole = first};
    const bool is_first_cut = box.top < top;
    bool has_center = box.top + box.height > middle;
    window.center = first;
    // Each row has some height, so there are no more of them than pixels.
    while (window.last + 1U < bk_projection_rows(scroll->projection)) {
        const bk_box next = row_box_near(scroll, window.last + 1U, &span);
        BK_ASSERT(next.top >= box.top + box.height);
        if (next.top >= bottom) break;
        box = next;
        window.last += 1;
        if (has_center) continue;
        window.center = window.last;
        has_center = box.top + box.height > middle;
    }
    window.last_whole = window.last;
    if (is_first_cut && window.first < window.last) window.first_whole += 1;
    const bool is_last_cut = box.top + box.height > bottom;
    if (is_last_cut && window.first_whole < window.last) window.last_whole -= 1;
    BK_ASSERT(window.first_whole <= window.last_whole);
    return window;
}

// With more long lines on the screen than the ones that are kept, looking at the last row may leave
// fewer rows than there were.
static void window_keep_inside(const bk_scroll *scroll, bk_scroll_window *window) {
    const uint32_t last = bk_projection_rows(scroll->projection) - 1U;
    BK_ASSERT(last < UINT32_MAX);
    if (window->last > last) window->last = last;
    if (window->first > last) window->first = last;
    if (window->center > last) window->center = last;
    if (window->first_whole > last) window->first_whole = last;
    if (window->last_whole > last) window->last_whole = last;
    BK_ASSERT(window->first_whole <= window->last_whole);
}

bk_scroll_window bk_scroll_window_get(bk_scroll *scroll) {
    BK_ASSERT(scroll->projection != NULL);
    uint64_t top = bk_scroll_top(scroll);
    bk_scroll_window window = {.top = top};
    scroll_asked asked = {.row = NO_ROW};
    // Measuring may move what is there. Each turn but the last one measures some line.
    bk_settling settling = {.turns = 0};
    while (bk_projection_is_moving(scroll->projection, &settling)) {
        const uint64_t seen = without_space(scroll, top);
        window = window_from(scroll, top, bk_vertical_at(scroll->projection, seen).row);
        asked = top_asked(scroll);
        const uint64_t now = top_inside(scroll, asked.top);
        if (now == top) break;
        top = now;
    }
    window_keep_inside(scroll, &window);
    // What stays is what is seen first. At the end of the text, it is the end.
    if (asked.top == (int64_t)top) {
        const uint32_t place = bk_marks_range(&scroll->marks, scroll->mark).start;
        bk_box box;
        const uint32_t row = asked.row == NO_ROW ? place_box(scroll, place, &box) : asked.row;
        window_keep_inside(scroll, &window);
        if (row != window.first) row_keep(scroll, window.first, top);
        window_keep_inside(scroll, &window);
    }
    BK_ASSERT(window.first <= window.last);
    scroll->seen_changes = scroll->projection->spans.changes;
    scroll->seen_height = bk_vertical_height(scroll->projection);
    return window;
}

void bk_scroll_measure(bk_scroll *scroll) {
    const bk_projection *projection = scroll->projection;
    BK_ASSERT(projection != NULL);
    const uint64_t height = bk_vertical_height(projection);
    BK_ASSERT(height > 0);
    if (scroll->seen_height == height && scroll->seen_changes == projection->spans.changes) return;
    (void)bk_scroll_window_get(scroll);
}

// Reveal
// -------------------------------------------------------------------------------------------

// All in parts of a pixel.
typedef struct scroll_box {
    int64_t view; // Where the screen starts.
    int64_t view_size;
    int64_t start;
    int64_t end;
} scroll_box;

typedef struct scroll_answer {
    int64_t top; // Pixels.
    bool is_from_end;
} scroll_answer;

// `_computeMinimumScrolling`. It uses whole pixels.
static scroll_answer nearest_of(const scroll_box *box, bk_scroll_kind kind) {
    const int64_t view = box->view / PARTS;
    const int64_t size = box->view_size / PARTS;
    const int64_t start = box->start / PARTS;
    const int64_t end = box->end / PARTS;
    BK_ASSERT(size >= 0);
    BK_ASSERT(start <= end);
    if (end - start >= size || kind == BK_SCROLL_TOP) return (scroll_answer){.top = start};
    const bool is_above = kind != BK_SCROLL_BOTTOM && start < view;
    if (is_above) return (scroll_answer){.top = start};
    const bool is_from_end = kind == BK_SCROLL_BOTTOM || end > view + size;
    return (scroll_answer){.top = is_from_end ? end - size : view, .is_from_end = is_from_end};
}

static scroll_answer answer_of(const scroll_box *box, bk_scroll_kind kind, int64_t row_height) {
    BK_ASSERT(row_height > 0);
    BK_ASSERT(box->start <= box->end);
    const bool is_seen = box->view <= box->start && box->end <= box->view + box->view_size;
    const bool is_outside = kind == BK_SCROLL_CENTER_OUTSIDE || kind == BK_SCROLL_NEAR_TOP_OUTSIDE;
    if (box->end - box->start > box->view_size) return (scroll_answer){.top = box->start / PARTS};
    if (is_outside && is_seen) return (scroll_answer){.top = box->view / PARTS};
    if (kind == BK_SCROLL_NEAR_TOP || kind == BK_SCROLL_NEAR_TOP_OUTSIDE) {
        const int64_t fifth = box->view_size / 5;
        const int64_t space = 5 * row_height > fifth ? 5 * row_height : fifth;
        const int64_t wanted = box->start - space;
        const int64_t least = box->end - box->view_size;
        return (scroll_answer){.top = (wanted > least ? wanted : least) / PARTS};
    }
    if (kind == BK_SCROLL_CENTER || kind == BK_SCROLL_CENTER_OUTSIDE) {
        return (scroll_answer){.top = (box->start + box->end - box->view_size) / PARTS / 2};
    }
    return nearest_of(box, kind);
}

// The rows that are seen before and after a cursor.
static void space_add(const bk_scroll *scroll, const bk_scroll_target *target, scroll_box *box) {
    const int64_t row_height = (int64_t)scroll->projection->row_height * PARTS;
    const bk_scroll_options *options = &scroll->options;
    BK_ASSERT(row_height > 0);
    BK_ASSERT(box->start <= box->end);
    if ((target->is_mouse || target->is_minimal) && !options->is_around_always) {
        // The one above is for who drags the mouse.
        if (!target->is_minimal) box->start -= row_height;
    } else {
        const int64_t asked = options->rows_around * row_height;
        const int64_t space = asked < box->view_size / 2 ? asked : box->view_size / 2;
        box->start -= space;
        if (space > row_height) box->end += space - row_height;
    }
    const bool is_down = target->kind == BK_SCROLL_NEAREST || target->kind == BK_SCROLL_BOTTOM;
    // The bar may cover the last one.
    if (!target->is_minimal && is_down) box->end += row_height;
}

// Where a part of the text starts, and where it ends. Where two rows meet it is not in the one
// that it does not touch. A place alone is where its cursor is painted.
static bk_box target_box(const bk_scroll *scroll, const bk_scroll_target *target, bool is_end) {
    const bk_mark_range range = target->range;
    BK_ASSERT(range.start <= range.end);
    BK_ASSERT(target->aside == 0 || range.start == range.end);
    bk_vertical_asked asked = {.place = {is_end ? range.end : range.start}, .aside = target->aside};
    if (range.start != range.end) asked.affinity = is_end ? BK_AFFINITY_LEFT : BK_AFFINITY_RIGHT;
    bk_box box;
    (void)asked_box(scroll, &asked, &box);
    return box;
}

// The rows that may be on the screen with a place. While they are a guess, the place may look so
// close to the start that nothing has to move, and be far from it.
static void around_measure(const bk_scroll *scroll, uint32_t place) {
    bk_projection *projection = scroll->projection;
    BK_ASSERT(projection->row_height > 0);
    BK_ASSERT(scroll->options.height <= BK_HEIGHT_MAX);
    const bk_reader reader = bk_document_reader(projection->document);
    const uint32_t line = bk_reader_place(&reader, (bk_byte){place}).of[BK_SUM_BREAKS];
    // Each line that is seen has some row.
    const uint32_t rows = (scroll->options.height / projection->row_height) + 1U;
    bk_projection_measure(projection, (bk_line){line}, rows);
}

void bk_scroll_reveal(bk_scroll *scroll, const bk_scroll_target *target) {
    BK_ASSERT(scroll->projection != NULL);
    BK_ASSERT(target->range.start <= target->range.end);
    const bk_mark_range range = target->range;
    // Now what is seen is measured, and then what will be.
    (void)bk_scroll_window_get(scroll);
    around_measure(scroll, range.start);
    if (range.end != range.start) around_measure(scroll, range.end);
    bk_box first = {.top = 0};
    bk_box last = {.top = 0};
    uint64_t view = 0;
    // Looking for the end may count more of the line of the start, or move all of it.
    bk_settling settling = {.turns = 0};
    while (bk_projection_is_moving(scroll->projection, &settling)) {
        first = target_box(scroll, target, false);
        last = target_box(scroll, target, true);
        view = bk_scroll_top(scroll);
    }
    // The end of what is hidden may be before a hint that has the start after it.
    if (last.top < first.top) last = first;
    BK_ASSERT(first.top <= last.top);
    scroll_box box = {
        .view = (int64_t)view * PARTS,
        .view_size = (int64_t)scroll->options.height * PARTS,
        .start = (int64_t)first.top * PARTS,
        .end = (int64_t)(last.top + last.height) * PARTS,
    };
    space_add(scroll, target, &box);
    if (target->is_cursors && box.end - box.start > box.view_size) return;
    const int64_t row_height = (int64_t)scroll->projection->row_height * PARTS;
    const scroll_answer answer = answer_of(&box, target->kind, row_height);
    // Neither of them past the end, as `bk_scroll_top_set` may go: it would follow the end when
    // more text comes.
    scroll->left = bk_scroll_left(scroll);
    const int64_t top = (int64_t)top_inside(scroll, answer.top);
    place_keep(scroll, answer.is_from_end ? range.end : range.start, top);
    // What stays has the hint before it, and what is shown has it after it.
    const bool is_one = range.start == range.end && target->aside == 0;
    if (is_one && (int64_t)first.top != top - scroll->from_row) BK_SEEN(HINT_ROWS_SHOWN);
}

void bk_scroll_reveal_columns(bk_scroll *scroll, const bk_scroll_columns *columns) {
    BK_ASSERT(columns->start <= columns->end);
    BK_ASSERT(columns->end <= UINT32_MAX / 4U);
    BK_ASSERT(columns->space_left <= BK_HEIGHT_MAX);
    BK_ASSERT(columns->space_right <= BK_HEIGHT_MAX);
    const bk_scroll_options *options = &scroll->options;
    uint32_t start = columns->start;
    uint32_t end = columns->end;
    if (!columns->is_minimal) {
        start = start > columns->space_left ? start - columns->space_left : 0;
        end += columns->space_right;
    }
    if (columns->is_cursors && end - start > options->width) return;
    const uint32_t width = options->width > options->bar_width ? options->width - options->bar_width
                                                               : 0;
    const scroll_box box = {
        .view = (int64_t)bk_scroll_left(scroll) * PARTS,
        .view_size = (int64_t)width * PARTS,
        .start = (int64_t)start * PARTS,
        .end = (int64_t)end * PARTS,
    };
    const int64_t left = nearest_of(&box, BK_SCROLL_NEAREST).top;
    // Nobody painted it yet, so nobody knows that there is something so wide. If rows wrap at the
    // width of the view there is nothing after it.
    if (!options->is_cut_at_width && scroll->widest < end) bk_scroll_widest_set(scroll, end);
    bk_scroll_left_set(scroll, left > 0 ? (uint64_t)left : 0);
}

#include "features/edit_boxes.h"

#include "base/arena.h"
#include "base/assert.h"
#include "base/bidi.h"
#include "base/divide.h"
#include "base/units.h"
#include "base/utf8.h"
#include "edit/rows.h"
#include "features/edit_colours.h"
#include "features/edit_lines.h"
#include "features/edit_look.h"
#include "features/edit_measure.h"
#include "features/edit_piece.h"
#include "features/suggestions.h"
#include "rules/grammar.h"
#include "rules/names.h"
#include "text/blocks.h"
#include "text/document.h"
#include "text/reader.h"
#include "view/line_walk.h"
#include "view/projection.h"
#include "view/row_order.h"
#include "view/showing.h"
#include "view/vertical.h"

#include <stdalign.h>
#include <stdbool.h>
#include <stddef.h>
#include <stdint.h>

#define SPACE_AFTER_OLD 20U // `ORIGINAL_END_PADDING`.
#define SPACE_AFTER_NEW 12U // `MODIFIED_END_PADDING`.
#define SPACE_BORDERS 2U
#define CURSOR_SPACE 50U
#define BESIDE_WIDTH_MIN 100U // Seen of the new lines, or less if the view is narrow.
#define WORD_LETTERS 3U       // From the old word to the new one.
#define WORD_PIXELS 4U
#define MARK_WIDTH 6U
#define MARK_HEIGHT 4U

bk_edit_boxes bk_edit_boxes_create(bk_arena *arena, uint32_t max, uint32_t pieces_max) {
    BK_ASSERT(pieces_max > 0);
    BK_ASSERT(max > 0);
    return (bk_edit_boxes){
        .boxes = bk_arena_take(arena, (uint64_t)max * sizeof(bk_edit_box), alignof(bk_edit_box)),
        .words = bk_arena_take(
            arena, (uint64_t)pieces_max * sizeof(bk_edit_word), alignof(bk_edit_word)),
        .max = max,
        .words_max = pieces_max,
        .room = {.line = BK_INDEX_NONE}};
}

void bk_edit_boxes_clear(bk_edit_boxes *self) {
    BK_ASSERT(self->count <= self->max);
    BK_ASSERT(self->max > 0);
    self->count = 0;
    self->left_out = 0;
    self->room = (bk_edit_room){.line = BK_INDEX_NONE};
}

void bk_edit_boxes_add(bk_edit_boxes *self, const bk_edit_box *box) {
    BK_ASSERT(self->count <= self->max);
    BK_ASSERT(box->height > 0);
    if (self->count == self->max) {
        self->left_out += 1U;
        return;
    }
    self->boxes[self->count] = *box;
    self->count += 1U;
}

static uint32_t boxes_least(uint32_t one, uint32_t other) {
    const uint32_t less = one < other ? one : other;
    BK_ASSERT(less <= one);
    BK_ASSERT(less <= other);
    return less;
}

// Letters that are measured
// ------------------------------------------------------------------------

// Goes along a line, so that each letter is measured once.
typedef struct boxes_walk {
    bk_edit_measure *measure;
    bk_name text;
    uint32_t at;
    uint64_t width;
} boxes_walk;

static uint64_t boxes_walk_to(boxes_walk *walk, uint32_t at) {
    BK_ASSERT(walk->at <= at);
    BK_ASSERT(at <= walk->text.size);
    if (at == walk->at) return walk->width;
    const bk_name part = {.text = &walk->text.text[walk->at], .size = at - walk->at};
    walk->width += bk_edit_measure_text(walk->measure, part, walk->width);
    walk->at = at;
    return walk->width;
}

// To the start of the letter that has a byte, or to its end. A part of one has no width of its own.
static uint32_t boxes_walk_whole(boxes_walk *walk, uint32_t byte, bool is_after) {
    uint32_t at = walk->at;
    BK_ASSERT(byte <= walk->text.size);
    while (at < byte) {
        const uint32_t bytes = bk_line_letter_bytes(&walk->text.text[at], walk->text.size - at);
        if (!is_after && bytes > byte - at) break;
        at += bytes;
    }
    (void)boxes_walk_to(walk, at);
    BK_ASSERT(walk->at == at);
    return at;
}

// Whether the letters may have another order than the one of the text.
static bool text_is_ordered(const bk_edit_measure *measure, const bk_edit_text *text) {
    BK_ASSERT(text->text.text != NULL || text->text.size == 0);
    BK_ASSERT(measure->axis == 0 || measure->order != NULL);
    if (measure->order == NULL) return false;
    if (measure->axis > 0 || text->side == BK_EDIT_TEXT_FROM_RIGHT) return true;
    if (bk_bidi_is_needed(text->text.text, text->text.size)) return true;
    return text->side == BK_EDIT_TEXT_BY_RULES &&
           bk_row_order_text_is_from_right(measure->order, text->text.text, text->text.size);
}

// From where the letters are painted to one of them.
static uint32_t text_pixels(const bk_edit_text *text, const boxes_walk *walk) {
    BK_ASSERT(walk->at >= text->skip);
    BK_ASSERT(walk->measure->units > 0);
    const uint64_t width = walk->width > text->skip_width ? walk->width - text->skip_width : 0;
    return bk_pixels_of(width, walk->measure->units);
}

static void text_box(
    bk_edit_boxes *self, const bk_edit_text *text, boxes_walk *walk, bk_edit_span span) {
    BK_ASSERT(span.start < span.end);
    BK_ASSERT(span.end <= text->text.size);
    (void)boxes_walk_to(walk, span.start);
    const uint32_t from = text_pixels(text, walk);
    (void)boxes_walk_to(walk, span.end);
    const uint32_t to = text_pixels(text, walk);
    const bool is_text = text->kind == BK_EDIT_BOX_TEXT || text->kind == BK_EDIT_BOX_TEXT_OLD;
    BK_ASSERT(is_text);
    const bk_edit_box box = {.top = text->top,
        .left = text->left + from,
        .width = to - from,
        .height = text->height,
        .kind = (uint32_t)text->kind,
        .text = text->origin + span.start,
        .text_bytes = span.end - span.start};
    bk_edit_boxes_add(self, &box);
}

// Up to where the letters are whole before the end of the room.
static uint32_t text_end(bk_edit_measure *measure, uint32_t width_max, const bk_edit_text *text) {
    boxes_walk walk = {.measure = measure, .text = text->text};
    BK_ASSERT(text->skip <= text->text.size);
    if (width_max == UINT32_MAX) return text->text.size;
    (void)boxes_walk_to(&walk, text->skip);
    while (walk.at < text->text.size) {
        const uint32_t before = walk.at;
        const uint32_t bytes = bk_line_letter_bytes(
            &text->text.text[before], text->text.size - before);
        BK_ASSERT(bytes > 0);
        (void)boxes_walk_to(&walk, before + bytes);
        if (text_pixels(text, &walk) > width_max) return before;
    }
    return text->text.size;
}

// Letters that are together, as a box from the left of all of them.
static bk_edit_box ordered_box(const bk_edit_measure *measure, const bk_edit_text *text,
    const bk_row_order_box *own, bk_edit_box_kind kind) {
    const uint32_t left = bk_pixels_of(own->left, measure->units);
    const uint32_t right = bk_pixels_of(own->right, measure->units);
    const uint32_t all = bk_pixels_of(measure->order->right, measure->units);
    BK_ASSERT(left <= right);
    BK_ASSERT(right <= all);
    return (bk_edit_box){.top = text->top,
        .left = text->left + (measure->axis > 0 ? all - right : left),
        .width = right - left,
        .height = text->height,
        .kind = (uint32_t)kind};
}

// The letters of a run, but for its tabs.
static void ordered_run(bk_edit_boxes *self, bk_edit_measure *measure, const bk_edit_text *text,
    const bk_row_order_seen *run) {
    const bool is_from_right = run->level % 2U == 1U;
    bk_edit_box_kind kind = text->kind;
    BK_ASSERT(kind == BK_EDIT_BOX_TEXT || kind == BK_EDIT_BOX_TEXT_OLD);
    BK_ASSERT(run->range.start <= run->range.end);
    if (is_from_right) {
        kind = kind == BK_EDIT_BOX_TEXT ? BK_EDIT_BOX_TEXT_FROM_RIGHT
                                        : BK_EDIT_BOX_TEXT_OLD_FROM_RIGHT;
    }
    uint32_t start = run->range.start;
    for (uint32_t at = start; at <= run->range.end; at += 1) {
        const bool is_tab = at < run->range.end && text->text.text[text->skip + at] == '\t';
        if (at < run->range.end && !is_tab) continue;
        if (start < at) {
            const bk_row_order_box own = bk_row_order_around(
                measure->order, start, at, &measure->is_rough);
            bk_edit_box box = ordered_box(measure, text, &own, kind);
            box.text = text->origin + text->skip + start;
            box.text_bytes = at - start;
            bk_edit_boxes_add(self, &box);
        }
        start = at + 1U;
    }
}

// The letters in the order of the screen.
static void text_ordered(bk_edit_boxes *self, bk_edit_measure *measure, const bk_edit_text *text) {
    bk_row_order *order = measure->order;
    const uint8_t *letters = text->text.text;
    // From an axis, the end of a line may be at the left of everything. Nobody would see it.
    const uint32_t room = measure->axis > text->left ? measure->axis - text->left : 0;
    const uint32_t width_max = measure->axis > 0 ? boxes_least(text->width_max, room)
                                                 : text->width_max;
    uint32_t end = text_end(measure, width_max, text);
    // As in a row, what does not fit is not there.
    if (end > order->bytes_max) end = order->bytes_max;
    while (end > 0 && end < text->text.size && bk_utf8_is_tail(letters[end])) end -= 1U;
    if (end <= text->skip) return;
    bool is_from_right = text->side == BK_EDIT_TEXT_FROM_RIGHT;
    if (text->side == BK_EDIT_TEXT_BY_RULES) {
        is_from_right = bk_row_order_text_is_from_right(order, letters, end);
    }
    const bk_row_order_text line = {.text = letters,
        .bytes = end,
        .skip = text->skip,
        .skip_width = text->skip_width,
        .colours = text->colours,
        .colours_count = text->colours_count,
        .origin = text->origin,
        .is_from_right = is_from_right};
    bk_row_order_open_text(order, &line, &measure->is_rough);
    const uint32_t first = text->origin + text->skip;
    for (uint32_t index = 0; index < text->own_count; index += 1) {
        const bk_edit_span own = text->own[index];
        if (own.end <= first || own.start >= text->origin + end) continue;
        const uint32_t from = own.start > first ? own.start - first : 0;
        const uint32_t to = boxes_least(own.end - first, end - text->skip);
        bk_row_order_boxes walk = bk_row_order_boxes_of(order, from, to, &measure->is_rough);
        bk_row_order_box part;
        while (bk_row_order_boxes_next(order, &walk, &part)) {
            const bk_edit_box box = ordered_box(measure, text, &part, text->own_kind);
            bk_edit_boxes_add(self, &box);
        }
    }
    for (uint32_t index = 0; index < order->runs_count; index += 1) {
        const bk_row_order_seen run = bk_row_order_run_seen(order, index);
        ordered_run(self, measure, text, &run);
    }
    BK_ASSERT(end <= text->text.size);
    BK_ASSERT(order->runs_count > 0);
}

void bk_edit_boxes_text(bk_edit_boxes *self, bk_edit_measure *measure, const bk_edit_text *text) {
    BK_ASSERT(text->height > 0);
    if (text_is_ordered(measure, text)) {
        text_ordered(self, measure, text);
        return;
    }
    const uint32_t end = text_end(measure, text->width_max, text);
    BK_ASSERT(text->skip <= end);
    boxes_walk behind = {.measure = measure, .text = text->text};
    (void)boxes_walk_to(&behind, text->skip);
    for (uint32_t index = 0; index < text->own_count; index += 1) {
        const bk_edit_span own = text->own[index];
        if (own.end <= text->origin + text->skip) continue;
        if (own.start >= text->origin + end) break;
        const uint32_t from = own.start > text->origin + text->skip ? own.start - text->origin
                                                                    : text->skip;
        const uint32_t to = own.end < text->origin + end ? own.end - text->origin : end;
        if (from >= to) continue;
        const uint32_t start = boxes_walk_whole(&behind, from, false);
        const uint32_t left = text_pixels(text, &behind);
        // The one before may have taken all of the letter.
        if (boxes_walk_whole(&behind, to, true) == start) continue;
        const bk_edit_box box = {.top = text->top,
            .left = text->left + left,
            .width = text_pixels(text, &behind) - left,
            .height = text->height,
            .kind = (uint32_t)text->own_kind};
        bk_edit_boxes_add(self, &box);
    }
    boxes_walk letters = {.measure = measure, .text = text->text};
    uint32_t start = text->skip;
    for (uint32_t at = text->skip; at <= end; at += 1) {
        const bool is_tab = at < end && text->text.text[at] == '\t';
        if (at < end && !is_tab) continue;
        if (start < at) text_box(self, text, &letters, (bk_edit_span){start, at});
        start = at + 1U;
    }
}

// The old side ------------------------------------------------------------------------------------

static bool screen_has(const bk_edit_screen *screen, uint64_t top, uint64_t bottom) {
    BK_ASSERT(top <= bottom);
    BK_ASSERT(screen->width <= screen->width_all);
    if (screen->height == 0) return false;
    return bottom > screen->top && top < screen->top + screen->height;
}

bool bk_edit_screen_has_all(const bk_edit_screen *screen, uint64_t top, uint64_t bottom) {
    const uint64_t end = screen->top + screen->height;
    BK_ASSERT(top <= bottom);
    BK_ASSERT(screen->top <= end);
    return screen->height > 0 && top >= screen->top && bottom <= end;
}

bool bk_edit_screen_has_row(const bk_edit_screen *screen, uint64_t top, uint32_t height) {
    const uint64_t bottom = top + height;
    BK_ASSERT(height > 0);
    if (bk_edit_screen_has_all(screen, top, bottom)) return true;
    BK_ASSERT(bottom > top);
    return screen->height > 0 && top <= screen->top && bottom >= screen->top + screen->height;
}

static void frame_add(bk_edit_boxes *self, const bk_edit_screen *screen, bk_edit_box_kind kind,
    const bk_edit_stretch *frame) {
    BK_ASSERT(frame->left <= frame->right);
    BK_ASSERT(kind <= BK_EDIT_BOX_ARROW);
    if (frame->height == 0 || frame->left == frame->right) return;
    if (!screen_has(screen, frame->top, frame->top + frame->height)) return;
    const bk_edit_box box = {.top = frame->top,
        .left = frame->left,
        .width = frame->right - frame->left,
        .height = frame->height,
        .kind = (uint32_t)kind};
    bk_edit_boxes_add(self, &box);
}

// A box for each row of the screen that a range touches.
static void boxes_range_add(bk_edit_boxes *self, bk_edit_measure *measure,
    const bk_edit_boxes_question *question, bk_edit_word range, bk_edit_box_kind kind) {
    const bk_reader *reader = question->edit->reader;
    const uint32_t first = bk_reader_place(reader, range.start).of[BK_SUM_BREAKS];
    const uint32_t last = bk_reader_place(reader, range.end).of[BK_SUM_BREAKS];
    BK_ASSERT(range.start.at <= range.end.at);
    BK_ASSERT(first <= last);
    // The ones before the screen are not measured. The one at its top is: without that, where it is
    // would be a guess, as if the lines around it had the same rows.
    const uint64_t height = question->screen->top > measure->space_top
                                ? question->screen->top - measure->space_top
                                : 0;
    const uint32_t row_top = bk_vertical_at(measure->projection, height).row;
    const uint32_t seen = bk_projection_row(measure->projection, row_top).line;
    const uint32_t from = first > seen ? first : seen;
    for (uint32_t line = from; line <= last; line += 1) {
        if (!bk_projection_is_seen(measure->projection, (bk_line){line})) continue;
        const bk_edit_rows rows = bk_edit_measure_line(measure, line);
        if (rows.top >= question->screen->top + question->screen->height) return;
        const bk_line_bytes bytes = bk_reader_line(reader, (bk_line){line});
        const bk_byte start = {range.start.at > bytes.start ? range.start.at : bytes.start};
        const bk_byte end = {range.end.at < bytes.end ? range.end.at : bytes.end};
        if (start.at >= end.at) continue;
        const uint32_t row_first =
            bk_projection_place_of(measure->projection, start, BK_AFFINITY_RIGHT).row;
        const uint32_t row_last =
            bk_projection_place_of(measure->projection, end, BK_AFFINITY_LEFT).row;
        for (uint32_t row = row_first; row <= row_last; row += 1) {
            bk_edit_parts parts = bk_edit_measure_parts(measure, row, start, end);
            if (parts.all.top >= question->screen->top + question->screen->height) return;
            bk_edit_stretch part;
            while (bk_edit_measure_next(measure, &parts, &part)) {
                frame_add(self, question->screen, kind, &part);
            }
        }
    }
}

static void old_letters(
    bk_edit_boxes *self, bk_edit_measure *measure, const bk_edit_boxes_question *question) {
    BK_ASSERT(question->edit->count > 0);
    BK_ASSERT(question->edit->count <= self->words_max);
    for (uint32_t index = 0; index < question->edit->count; index += 1) {
        const bk_suggestion_edit *edit = &question->edit->pieces[index].edit;
        if (edit->start.at == edit->end.at) continue;
        const bk_edit_word range = {.start = edit->start, .end = edit->end};
        boxes_range_add(self, measure, question, range, BK_EDIT_BOX_OLD_LETTERS);
    }
}

// From the top of the first line that goes out to the end of the last one. Between two lines if
// none does. False if all of them are folded.
typedef struct old_rows {
    uint64_t top;
    uint64_t bottom;
    uint32_t height;     // Of the last one, for the new ones that have no old one.
    uint32_t line_first; // That is seen.
    uint32_t line_last;
} old_rows;

static bool old_rows_find(bk_edit_measure *measure, const bk_edit_lines *lines, old_rows *rows) {
    const bool is_between = lines->old_count == 0;
    const uint32_t before = lines->first > 0 ? lines->first - 1U : 0;
    const uint32_t from = is_between ? before : lines->first;
    const uint32_t end = is_between ? from + 1U : lines->first + lines->old_count;
    BK_ASSERT(from < end);
    const uint32_t first = bk_projection_line_seen(measure->projection, from, false);
    if (first >= end) return false;
    const uint32_t last = bk_projection_line_seen(measure->projection, end - 1U, true);
    BK_ASSERT(first <= last);
    const bk_edit_rows top = bk_edit_measure_line(measure, first);
    const bk_edit_rows bottom = first == last ? top : bk_edit_measure_line(measure, last);
    *rows = (old_rows){.top = top.top,
        .bottom = bottom.bottom,
        .height = bottom.height,
        .line_first = first,
        .line_last = last};
    if (!is_between) return true;
    rows->top = lines->first > 0 ? top.bottom : top.top;
    rows->bottom = rows->top;
    return true;
}

// The new side ------------------------------------------------------------------------------------

static uint32_t blanks_of(bk_name text) {
    uint32_t bytes = 0;
    BK_ASSERT(text.text != NULL || text.size == 0);
    while (bytes < text.size && (text.text[bytes] == ' ' || text.text[bytes] == '\t')) bytes += 1U;
    BK_ASSERT(bytes <= text.size);
    return bytes;
}

// The blanks at the start of a line of the document. Only one piece of the reader is looked at:
// more blanks than that are not usual.
static uint32_t blanks_of_line(const bk_reader *reader, uint32_t index) {
    const bk_line_bytes line = bk_reader_line(reader, (bk_line){index});
    BK_ASSERT(line.start <= line.end);
    const bk_chunk chunk = bk_reader_chunk_after(reader, (bk_byte){line.start});
    const uint32_t size = boxes_least(chunk.size_bytes, line.end - line.start);
    BK_ASSERT(size == 0 || chunk.text != NULL);
    return size > 0 ? blanks_of((bk_name){.text = chunk.text, .size = size}) : 0;
}

// How many letters of the start of each line are the same blanks: `getPrefixTrim`. The first line
// that is seen always counts, as the boxes start there.
static uint32_t prefix_of(const bk_edit_look_question *edit, uint32_t line_seen, bool is_only_old) {
    const bk_edit_lines *lines = edit->lines;
    const uint32_t count = boxes_least(lines->old_count, BK_EDIT_MEASURE_LINES_MAX);
    BK_ASSERT(edit->count > 0);
    BK_ASSERT(line_seen >= lines->first);
    uint32_t prefix = blanks_of_line(edit->reader, line_seen);
    for (uint32_t index = 0; index < count; index += 1) {
        prefix = boxes_least(prefix, blanks_of_line(edit->reader, lines->first + index));
    }
    for (uint32_t index = 0; index < lines->new_count && !is_only_old; index += 1) {
        const bk_name line = bk_edit_lines_get(lines, index);
        if (line.size > 0) prefix = boxes_least(prefix, blanks_of(line));
    }
    for (uint32_t index = 0; index < edit->count; index += 1) {
        const bk_suggestion_edit *piece = &edit->pieces[index].edit;
        const uint32_t line = bk_reader_place(edit->reader, piece->start).of[BK_SUM_BREAKS];
        const uint32_t start = bk_reader_line(edit->reader, (bk_line){line}).start;
        const bool is_one = bk_reader_place(edit->reader, piece->end).of[BK_SUM_BREAKS] == line;
        prefix = boxes_least(prefix, is_one ? piece->start.at - start : 0);
    }
    return prefix;
}

// How the new lines are placed.
typedef struct new_place {
    uint64_t top;
    uint32_t left;
    uint32_t skip;    // Bytes of each line, or columns of its indentation.
    bool is_columns;  // The second one.
    uint32_t heights; // Of who has no old line.
    uint32_t from;    // The ones before this one are not painted here.
} new_place;

// The bytes of the indentation that are not painted: `indentSizeToIndentLength`.
static uint32_t skip_columns(bk_name line, uint32_t columns, uint32_t tab) {
    uint32_t at = 0;
    uint32_t column = 0;
    BK_ASSERT(tab > 0);
    BK_ASSERT(line.text != NULL || line.size == 0);
    while (at < line.size && column < columns) {
        if (line.text[at] != ' ' && line.text[at] != '\t') break;
        column += line.text[at] == '\t' ? tab : 1U;
        at += 1U;
    }
    return at;
}

// The least indentation of the new lines, in whole tabs.
static uint32_t columns_of(const bk_edit_lines *lines, uint32_t tab) {
    uint32_t columns = UINT32_MAX;
    BK_ASSERT(tab > 0);
    for (uint32_t index = 0; index < lines->new_count; index += 1) {
        const bk_name line = bk_edit_lines_get(lines, index);
        const uint32_t blanks = blanks_of(line);
        uint32_t own = 0;
        for (uint32_t at = 0; at < blanks; at += 1) own += line.text[at] == '\t' ? tab : 1U;
        columns = boxes_least(columns, own - (own % tab));
    }
    BK_ASSERT(columns == UINT32_MAX || columns % tab == 0);
    return columns == UINT32_MAX ? 0 : columns;
}

static uint32_t new_skip(const bk_edit_lines *lines, uint32_t index, const new_place *place,
    const bk_edit_boxes_question *question) {
    const bk_name line = bk_edit_lines_get(lines, index);
    BK_ASSERT(index < lines->new_count);
    if (place->is_columns) return skip_columns(line, place->skip, question->tab);
    BK_ASSERT(place->skip <= line.size || line.size == 0);
    return boxes_least(place->skip, line.size);
}

static uint32_t new_width(
    bk_edit_measure *measure, const new_place *place, const bk_edit_boxes_question *question) {
    const bk_edit_lines *lines = question->edit->lines;
    uint32_t widest = 0;
    BK_ASSERT(place != NULL);
    for (uint32_t index = 0; index < lines->new_count; index += 1) {
        boxes_walk walk = {.measure = measure, .text = bk_edit_lines_get(lines, index)};
        const uint64_t before = boxes_walk_to(&walk, new_skip(lines, index, place, question));
        const uint64_t all = boxes_walk_to(&walk, walk.text.size);
        BK_ASSERT(before <= all);
        const uint32_t width = bk_pixels_of(all - before, measure->units);
        if (width > widest) widest = width;
    }
    return widest;
}

// As high as the old line that it takes the place of, or as the last one.
static uint32_t new_height(
    bk_edit_measure *measure, const bk_edit_lines *lines, uint32_t index, uint32_t usual) {
    const uint32_t line = lines->first + index;
    BK_ASSERT(usual > 0);
    BK_ASSERT(index < lines->new_count);
    if (index >= boxes_least(lines->old_count, BK_EDIT_MEASURE_LINES_MAX)) return usual;
    if (!bk_projection_is_seen(measure->projection, (bk_line){line})) return usual;
    return bk_edit_measure_line(measure, line).height;
}

static uint64_t new_heights(bk_edit_measure *measure, const bk_edit_lines *lines, uint32_t usual) {
    uint64_t height = 0;
    BK_ASSERT(usual > 0);
    for (uint32_t index = 0; index < lines->new_count; index += 1) {
        height += new_height(measure, lines, index, usual);
    }
    BK_ASSERT(height < UINT32_MAX);
    return height;
}

// Some of the new letters, with the tokens that they have.
static void new_text(bk_edit_boxes *self, bk_edit_measure *measure,
    const bk_edit_boxes_question *question, bk_edit_text text) {
    BK_ASSERT(text.kind == BK_EDIT_BOX_TEXT);
    BK_ASSERT(text.colours_count == 0);
    // A line may have another direction than the others, and what takes its place has the same.
    const bool is_given = measure->order != NULL &&
                          measure->order->rules.direction != BK_ROW_BY_TEXT;
    if (is_given && text.side == BK_EDIT_TEXT_BY_RULES) {
        text.side = measure->axis > 0 ? BK_EDIT_TEXT_FROM_RIGHT : BK_EDIT_TEXT_FROM_LEFT;
    }
    if (measure->order != NULL && question->colours != NULL && text.text.size > 0) {
        const bk_edit_span found = bk_edit_colours_get(
            question->colours, question->edit->lines, text.origin, text.origin + text.text.size);
        text.colours = &question->colours->colours[found.start];
        text.colours_count = found.end - found.start;
    }
    bk_edit_boxes_text(self, measure, &text);
}

// The letters of the new lines that are on the screen.
static void new_lines(bk_edit_boxes *self, bk_edit_measure *measure, const new_place *place,
    const bk_edit_boxes_question *question) {
    const bk_edit_lines *lines = question->edit->lines;
    const bk_edit_screen *screen = question->screen;
    uint64_t top = place->top;
    BK_ASSERT(place->heights > 0);
    for (uint32_t index = place->from; index < lines->new_count; index += 1) {
        if (top >= screen->top + screen->height) return;
        const uint32_t height = new_height(measure, lines, index, place->heights);
        const uint64_t own = top;
        top += height;
        if (!screen_has(screen, own, top)) continue;
        boxes_walk walk = {.measure = measure, .text = bk_edit_lines_get(lines, index)};
        const uint32_t skip = new_skip(lines, index, place, question);
        const bk_edit_text text = {.text = walk.text,
            .origin = lines->starts[index],
            .own = lines->changes,
            .own_count = question->edit->count,
            .kind = BK_EDIT_BOX_TEXT,
            .own_kind = BK_EDIT_BOX_NEW_LETTERS,
            .skip = skip,
            .skip_width = boxes_walk_to(&walk, skip),
            .top = own,
            .left = place->left,
            .height = height,
            .width_max = UINT32_MAX};
        new_text(self, measure, question, text);
    }
    BK_ASSERT(top >= place->top);
}

// From the right side -----------------------------------------------------------------------------

// Whether the first line that changes goes from right to left.
static bool edit_is_from_right(bk_edit_measure *measure, const bk_edit_boxes_question *question) {
    const bk_edit_lines *lines = question->edit->lines;
    BK_ASSERT(measure->order != NULL);
    BK_ASSERT(lines->old_count > 0 || lines->new_count > 0);
    if (lines->old_count == 0) {
        const bk_name line = bk_edit_lines_get(lines, 0);
        return bk_row_order_text_is_from_right(measure->order, line.text, line.size);
    }
    const uint32_t first = bk_projection_line_seen(measure->projection, lines->first, false);
    if (first >= lines->first + lines->old_count) return false;
    return bk_edit_measure_is_from_right(measure, first);
}

// The screen as it is seen from the axis, if there is one: no old letter is after it.
static bk_edit_screen axis_open(bk_edit_measure *measure, const bk_edit_boxes_question *question) {
    const bk_edit_lines *lines = question->edit->lines;
    bk_edit_screen screen = *question->screen;
    BK_ASSERT(measure->axis == 0);
    BK_ASSERT(screen.width <= screen.width_all);
    if (measure->order == NULL || !edit_is_from_right(measure, question)) return screen;
    const uint32_t old = bk_edit_measure_widest(
        measure, lines->first, lines->first + lines->old_count);
    uint32_t axis = screen.width > 0 ? screen.width : 1U;
    if (old > axis) axis = old;
    measure->axis = axis;
    const uint32_t right = screen.left + screen.width;
    screen.left = axis > right ? axis - right : 0;
    return screen;
}

void bk_edit_boxes_turn(bk_edit_boxes *self, bk_edit_measure *measure, uint32_t first) {
    const uint32_t axis = measure->axis;
    BK_ASSERT(first <= self->count);
    BK_ASSERT(self->count <= self->max);
    measure->axis = 0;
    if (axis == 0) return;
    for (uint32_t index = first; index < self->count; index += 1) {
        bk_edit_box *box = &self->boxes[index];
        // What is at the left of everything has no pixel. The letters were cut before it.
        const uint32_t start = boxes_least(box->left, axis);
        const uint32_t end = boxes_least(box->left + box->width, axis);
        box->left = axis - end;
        box->width = end - start;
        if (box->kind == (uint32_t)BK_EDIT_BOX_ARROW) box->kind = BK_EDIT_BOX_ARROW_FROM_RIGHT;
    }
}

// Where something starts that has to end before the axis: nobody can move the screen to what is at
// the left of everything. The other side has no end.
static uint32_t axis_fit(const bk_edit_measure *measure, uint32_t left, uint32_t width) {
    BK_ASSERT(measure->axis == 0 || measure->order != NULL);
    BK_ASSERT(width < UINT32_MAX / 2U);
    if (measure->axis == 0 || left + width <= measure->axis) return left;
    return measure->axis > width ? measure->axis - width : 0;
}

// Each way ----------------------------------------------------------------------------------------

static void make_lines(
    bk_edit_boxes *self, bk_edit_measure *measure, const bk_edit_boxes_question *question) {
    const bk_edit_lines *lines = question->edit->lines;
    old_rows rows = {.top = 0};
    if (!old_rows_find(measure, lines, &rows)) return;
    BK_ASSERT(lines->old_count > 0);
    const uint32_t prefix = prefix_of(question->edit, rows.line_first, false);
    new_place place = {.top = rows.bottom, .skip = prefix, .heights = rows.height};
    const uint32_t old = bk_edit_measure_widest(
        measure, lines->first, lines->first + lines->old_count);
    const uint32_t width = new_width(measure, &place, question);
    const uint32_t left = axis_fit(
        measure, bk_edit_measure_indent(measure, rows.line_first, prefix), width);
    place.left = left;
    const uint32_t right = old > left + width ? old : left + width;
    const uint32_t height = (uint32_t)new_heights(measure, lines, rows.height);
    BK_ASSERT(rows.top < rows.bottom);
    const bk_edit_stretch over = {.top = rows.top,
        .left = left,
        .right = right,
        .height = (uint32_t)(rows.bottom - rows.top)};
    const bk_edit_stretch under = {
        .top = rows.bottom, .left = left, .right = right, .height = height};
    frame_add(self, question->screen, BK_EDIT_BOX_OLD, &over);
    frame_add(self, question->screen, BK_EDIT_BOX_NEW, &under);
    if (question->edit->shift == BK_EDIT_SHIFT_ALWAYS) {
        self->room.line = rows.line_last;
        self->room.height = height;
    }
    new_lines(self, measure, &place, question);
    old_letters(self, measure, question);
}

// The widest row of the lines that both sides take from one on: `displayRange`.
static uint32_t beside_old_width(
    bk_edit_measure *measure, const bk_edit_boxes_question *question, uint32_t first) {
    const bk_edit_lines *lines = question->edit->lines;
    const uint32_t count = lines->old_count > lines->new_count ? lines->old_count
                                                               : lines->new_count;
    const uint32_t all = bk_reader_end(question->edit->reader).of[BK_SUM_BREAKS] + 1U;
    BK_ASSERT(count > 0);
    BK_ASSERT(first <= lines->first);
    BK_ASSERT(lines->first <= all);
    return bk_edit_measure_widest(measure, first, first + boxes_least(count, all - first));
}

bool bk_edit_boxes_fit(bk_edit_measure *measure, const bk_edit_boxes_question *question) {
    const new_place place = {.skip = 0};
    BK_ASSERT(question->edit->lines->new_count > 0 || question->edit->lines->old_count > 0);
    (void)axis_open(measure, question);
    const uint32_t old = beside_old_width(measure, question, question->edit->lines->first);
    measure->axis = 0;
    const uint32_t width = new_width(measure, &place, question);
    BK_ASSERT(question->screen->width <= question->screen->width_all);
    const uint64_t wanted = (uint64_t)old + width + SPACE_AFTER_OLD + SPACE_AFTER_NEW +
                            SPACE_BORDERS;
    return wanted < question->screen->width;
}

// Where new lines that go between two of the text are: under the one before. Nothing goes out, so
// if the screen ends there nobody would see that there is something. Then they go up, as far as
// they need if there is room. Monaco leaves them out of the screen.
static uint64_t beside_top(const bk_edit_screen *screen, const old_rows *rows, uint32_t height) {
    const uint64_t end = screen->top + screen->height;
    BK_ASSERT(rows->top == rows->bottom);
    BK_ASSERT(rows->height > 0);
    if (rows->top + rows->height <= end || rows->top < rows->height) return rows->top;
    if (!bk_edit_screen_has_row(screen, rows->top - rows->height, rows->height)) return rows->top;
    return height < screen->height ? end - height : screen->top;
}

// Where the new lines start: after the old ones from `first` on, or before if they would go out of
// the screen, but not over the cursor.
static uint32_t beside_left(bk_edit_measure *measure, const bk_edit_boxes_question *question,
    uint32_t first, uint32_t width) {
    const bk_edit_lines *lines = question->edit->lines;
    const bk_edit_screen *screen = question->screen;
    const bk_byte cursor = question->edit->cursor;
    const uint32_t line = bk_reader_place(question->edit->reader, cursor).of[BK_SUM_BREAKS];
    const uint32_t area = screen->width + screen->left;
    uint32_t seen = boxes_least(boxes_least(screen->width_all * 3U / 10U, width), BESIDE_WIDTH_MIN);
    seen = boxes_least(seen, area);
    uint32_t most = area - seen;
    BK_ASSERT(most <= area);
    if (line >= first && line < first + lines->new_count) {
        const uint32_t left = bk_edit_measure_spot(measure, cursor, BK_AFFINITY_NONE).left;
        const uint32_t after = boxes_least(left + CURSOR_SPACE, area);
        if (after > most) most = after;
    }
    BK_ASSERT(most <= area);
    return boxes_least(beside_old_width(measure, question, first) + SPACE_AFTER_OLD, most);
}

static void make_beside(
    bk_edit_boxes *self, bk_edit_measure *measure, const bk_edit_boxes_question *question) {
    const bk_edit_lines *lines = question->edit->lines;
    old_rows rows = {.top = 0};
    if (!old_rows_find(measure, lines, &rows)) return;
    const uint32_t height = (uint32_t)new_heights(measure, lines, rows.height);
    const uint32_t old = (uint32_t)(rows.bottom - rows.top);
    const uint64_t top = lines->old_count > 0 ? rows.top
                                              : beside_top(question->screen, &rows, height);
    // The lines that it goes beside, if it goes up.
    const uint64_t up = bk_divide(rows.top - top + rows.height - 1U, rows.height).whole;
    const uint32_t first = lines->first > up ? lines->first - (uint32_t)up : 0;
    new_place place = {.top = top,
        .skip = columns_of(lines, question->tab),
        .is_columns = true,
        .heights = rows.height};
    const uint32_t width = new_width(measure, &place, question);
    place.left = axis_fit(
        measure, beside_left(measure, question, first, width), width + SPACE_AFTER_NEW);
    BK_ASSERT(old > 0 || height > 0);
    const bk_edit_stretch code = {.top = rows.top, .right = place.left, .height = old};
    const bk_edit_stretch preview = {.top = top,
        .left = place.left,
        .right = place.left + width + SPACE_AFTER_NEW,
        .height = old > height ? old : height};
    BK_ASSERT(preview.left < preview.right);
    frame_add(self, question->screen, BK_EDIT_BOX_OLD, &code);
    frame_add(self, question->screen, BK_EDIT_BOX_NEW, &preview);
    new_lines(self, measure, &place, question);
    old_letters(self, measure, question);
}

static void make_deletion(
    bk_edit_boxes *self, bk_edit_measure *measure, const bk_edit_boxes_question *question) {
    const bk_edit_lines *lines = question->edit->lines;
    old_rows rows = {.top = 0};
    if (!old_rows_find(measure, lines, &rows)) return;
    const uint32_t prefix = prefix_of(question->edit, rows.line_first, true);
    const uint32_t left = bk_edit_measure_indent(measure, rows.line_first, prefix);
    const uint32_t old = bk_edit_measure_widest(
        measure, lines->first, lines->first + lines->old_count);
    const uint32_t right = old > question->narrow ? old : question->narrow;
    BK_ASSERT(rows.top <= rows.bottom);
    BK_ASSERT(question->narrow > 0);
    const bk_edit_stretch frame = {.top = rows.top,
        .left = left,
        .right = right > left ? right : left,
        .height = (uint32_t)(rows.bottom - rows.top)};
    frame_add(self, question->screen, BK_EDIT_BOX_OLD, &frame);
    old_letters(self, measure, question);
}

// Whether any of the rows of the old word is seen. They go one after another, all as high.
static bool word_is_seen(const bk_edit_screen *screen, const bk_edit_spot *first, uint32_t rows) {
    BK_ASSERT(first->height > 0);
    BK_ASSERT(rows > 0);
    const uint64_t before = screen->top > first->top ? screen->top - first->top : 0;
    const uint64_t near = bk_divide(before, first->height).whole;
    for (uint64_t row = near; row < rows && row <= near + 1U; row += 1) {
        const uint64_t top = first->top + (row * first->height);
        if (bk_edit_screen_has_row(screen, top, first->height)) return true;
    }
    return false;
}

// Where the new word goes: under the first row of the old one. Monaco lets it go out of the screen
// there. If the old one is seen, the new one goes over it or as close as the screen lets it.
static uint64_t word_top(const bk_edit_screen *screen, const bk_edit_spot *first, uint32_t rows) {
    const uint32_t height = first->height;
    const uint64_t under = first->top + height + WORD_PIXELS;
    const uint64_t away = (uint64_t)height + WORD_PIXELS;
    BK_ASSERT(height > 0);
    BK_ASSERT(under > first->top);
    if (bk_edit_screen_has_all(screen, under, under + height)) return under;
    if (!word_is_seen(screen, first, rows)) return under;
    if (first->top >= screen->top + away) return first->top - away;
    if (under < screen->top || height >= screen->height) return screen->top;
    return screen->top + screen->height - height;
}

static uint32_t boxes_clamp(uint32_t at, uint32_t start, uint32_t end) {
    BK_ASSERT(start <= end);
    const uint32_t least = at < end ? at : end;
    BK_ASSERT(least <= end);
    return least > start ? least : start;
}

// If one line changes, only what the word has in it. The piece may have the break before that line
// or the one after it, and the word may grow over them. Both sides have the same there, so it
// changes nothing, and no box has two rows of letters.
static bk_edit_word word_in_line(const bk_edit_look_question *edit, const bk_edit_word *word) {
    const bk_edit_lines *lines = edit->lines;
    BK_ASSERT(word->start.at <= word->end.at);
    BK_ASSERT(word->text.start <= word->text.end);
    if (lines->old_count != 1 || lines->new_count != 1) return *word;
    const bk_line_bytes line = bk_reader_line(edit->reader, (bk_line){lines->first});
    const uint32_t start = lines->starts[0];
    const uint32_t end = start + bk_edit_lines_get(lines, 0).size;
    return (bk_edit_word){.start = {boxes_clamp(word->start.at, line.start, line.end)},
        .end = {boxes_clamp(word->end.at, line.start, line.end)},
        .text = {
            boxes_clamp(word->text.start, start, end), boxes_clamp(word->text.end, start, end)}};
}

static void word_add(bk_edit_boxes *self, bk_edit_measure *measure,
    const bk_edit_boxes_question *question, const bk_edit_word *grown) {
    const bk_edit_word own = word_in_line(question->edit, grown);
    const bk_edit_word *word = &own;
    const bool is_nothing = own.start.at == own.end.at && own.text.start == own.text.end;
    if (is_nothing) return;
    const bk_edit_screen *screen = question->screen;
    const bk_edit_lines *lines = question->edit->lines;
    const uint32_t line = bk_reader_place(question->edit->reader, word->start).of[BK_SUM_BREAKS];
    if (!bk_projection_is_seen(measure->projection, (bk_line){line})) return;
    boxes_range_add(self, measure, question, *word, BK_EDIT_BOX_OLD);
    const bk_edit_spot spot = bk_edit_measure_spot(measure, word->start, BK_AFFINITY_RIGHT_OF_HINT);
    const uint32_t arrow = WORD_LETTERS * question->narrow;
    const uint32_t row_last =
        bk_projection_place_of(measure->projection, word->end, BK_AFFINITY_LEFT).row;
    const uint32_t rows = row_last > spot.row ? row_last - spot.row + 1U : 1U;
    const uint64_t top = word_top(screen, &spot, rows);
    const bk_name text = {
        .text = &lines->text[word->text.start], .size = word->text.end - word->text.start};
    BK_ASSERT(word->text.start <= word->text.end);
    BK_ASSERT(word->text.end <= lines->text_bytes);
    boxes_walk walk = {.measure = measure, .text = text};
    const uint32_t width = bk_pixels_of(boxes_walk_to(&walk, text.size), measure->units);
    // The first letter of the word may be at its other side.
    uint32_t left = spot.left;
    if (measure->order != NULL && word->start.at < word->end.at) {
        left = bk_edit_measure_stretch(measure, spot.row, word->start, word->end).left;
    }
    left = axis_fit(measure, left, arrow + width);
    const bk_edit_stretch from = {
        .top = top, .left = left, .right = left + arrow, .height = spot.height};
    const bk_edit_stretch to = {
        .top = top, .left = left + arrow, .right = left + arrow + width, .height = spot.height};
    frame_add(self, screen, BK_EDIT_BOX_ARROW, &from);
    frame_add(self, screen, BK_EDIT_BOX_NEW, &to);
    if (!screen_has(screen, top, top + spot.height) || text.size == 0) return;
    const bk_edit_text letters = {.text = text,
        .origin = word->text.start,
        .kind = BK_EDIT_BOX_TEXT,
        .top = top,
        .left = to.left,
        .height = spot.height,
        .width_max = UINT32_MAX};
    new_text(self, measure, question, letters);
}

static void make_words(
    bk_edit_boxes *self, bk_edit_measure *measure, const bk_edit_boxes_question *question) {
    BK_ASSERT(question->edit->count <= self->words_max);
    const uint32_t count = bk_edit_look_words(question->edit, self->words);
    BK_ASSERT(count > 0);
    for (uint32_t index = 0; index < count; index += 1) {
        word_add(self, measure, question, &self->words[index]);
    }
}

// The letters go in their row, and what is after them moves.
static void make_insertion(
    bk_edit_boxes *self, bk_edit_measure *measure, const bk_edit_boxes_question *question) {
    const bk_suggestion_edit *edit = &question->edit->pieces[0].edit;
    const bk_reader *reader = question->edit->reader;
    const uint32_t line = bk_reader_place(reader, edit->start).of[BK_SUM_BREAKS];
    BK_ASSERT(question->edit->count == 1);
    BK_ASSERT(edit->text.size > 0);
    if (!bk_projection_is_seen(measure->projection, (bk_line){line})) return;
    const bk_edit_spot spot = bk_edit_measure_spot(measure, edit->start, BK_AFFINITY_LEFT_OF_HINT);
    boxes_walk walk = {.measure = measure, .text = edit->text};
    self->room.place = edit->start;
    self->room.width = bk_pixels_of(boxes_walk_to(&walk, edit->text.size), measure->units);
    if (!screen_has(question->screen, spot.top, spot.top + spot.height)) return;
    const bk_edit_gap gap = bk_edit_measure_gap(measure, edit->start, self->room.width);
    const bk_edit_text letters = {.text = edit->text,
        .origin = question->edit->lines->changes[0].start,
        .own = question->edit->lines->changes,
        .own_count = 1,
        .kind = BK_EDIT_BOX_TEXT,
        .own_kind = BK_EDIT_BOX_NEW_LETTERS,
        .top = spot.top,
        .left = gap.left,
        .height = spot.height,
        .width_max = gap.width,
        .side = gap.is_from_right ? BK_EDIT_TEXT_FROM_RIGHT : BK_EDIT_TEXT_FROM_LEFT};
    new_text(self, measure, question, letters);
}

// Around the rows that come in, without the empty ones at both ends, nor their indentation.
static void rows_frame(bk_edit_boxes *self, bk_edit_measure *measure, const new_place *place,
    const bk_edit_boxes_question *question) {
    const bk_edit_lines *lines = question->edit->lines;
    uint32_t first = place->from;
    uint32_t end = lines->new_count;
    BK_ASSERT(first <= end);
    while (first < end &&
           blanks_of(bk_edit_lines_get(lines, first)) == bk_edit_lines_get(lines, first).size) {
        first += 1U;
    }
    while (first < end && blanks_of(bk_edit_lines_get(lines, end - 1U)) ==
                              bk_edit_lines_get(lines, end - 1U).size) {
        end -= 1U;
    }
    uint32_t left = UINT32_MAX;
    uint32_t right = 0;
    for (uint32_t index = first; index < end; index += 1) {
        boxes_walk walk = {.measure = measure, .text = bk_edit_lines_get(lines, index)};
        const uint64_t blanks = boxes_walk_to(&walk, blanks_of(walk.text));
        if (blanks == walk.width && walk.at == walk.text.size) continue;
        left = boxes_least(left, bk_pixels_of(blanks, measure->units));
        const uint32_t own = bk_pixels_of(boxes_walk_to(&walk, walk.text.size), measure->units);
        if (own > right) right = own;
    }
    BK_ASSERT(first == end || left <= right);
    if (first == end) return;
    const bk_edit_stretch frame = {
        .top = place->top + ((uint64_t)(first - place->from) * place->heights),
        .left = left,
        .right = right,
        .height = (end - first) * place->heights};
    frame_add(self, question->screen, BK_EDIT_BOX_NEW, &frame);
}

// The same in a row of two directions, where what goes in may move any letter: all of it is painted
// again.
static void rows_first_whole(
    bk_edit_boxes *self, bk_edit_measure *measure, const bk_edit_boxes_question *question) {
    const bk_edit_lines *lines = question->edit->lines;
    const bk_byte start = question->edit->pieces[0].edit.start;
    const uint32_t row =
        bk_projection_place_of(measure->projection, start, BK_AFFINITY_LEFT_OF_HINT).row;
    uint32_t skip = 0;
    const bk_edit_stretch cover = bk_edit_measure_row(measure, row, &skip);
    BK_ASSERT(cover.height > 0);
    frame_add(self, question->screen, BK_EDIT_BOX_COVER, &cover);
    if (!screen_has(question->screen, cover.top, cover.top + cover.height)) return;
    boxes_walk walk = {.measure = measure, .text = bk_edit_lines_get(lines, 0)};
    BK_ASSERT(skip <= walk.text.size);
    const bk_edit_text text = {.text = walk.text,
        .own = lines->changes,
        .own_count = 1,
        .kind = BK_EDIT_BOX_TEXT,
        .own_kind = BK_EDIT_BOX_NEW_LETTERS,
        .skip = skip,
        .skip_width = boxes_walk_to(&walk, skip),
        .top = cover.top,
        .left = cover.left,
        .height = cover.height,
        .width_max = UINT32_MAX};
    new_text(self, measure, question, text);
}

// Whether the row of a place, or the line that takes its place, has letters of both directions.
static bool rows_first_is_ordered(
    bk_edit_measure *measure, const bk_edit_boxes_question *question) {
    const bk_name line = bk_edit_lines_get(question->edit->lines, 0);
    BK_ASSERT(question->edit->count > 0);
    BK_ASSERT(question->edit->lines->new_count > 0);
    if (measure->order == NULL) return false;
    if (measure->axis > 0 || bk_bidi_is_needed(line.text, line.size)) return true;
    const bk_byte start = question->edit->pieces[0].edit.start;
    const uint32_t row =
        bk_projection_place_of(measure->projection, start, BK_AFFINITY_LEFT_OF_HINT).row;
    return bk_edit_measure_parts(measure, row, start, start).is_ordered;
}

// The first of the new lines goes on in the row of the place, and what was after it goes with the
// last one.
static void rows_first(
    bk_edit_boxes *self, bk_edit_measure *measure, const bk_edit_boxes_question *question) {
    const bk_edit_lines *lines = question->edit->lines;
    const bk_byte start = question->edit->pieces[0].edit.start;
    const bk_line_bytes line = bk_reader_line(question->edit->reader, (bk_line){lines->first});
    const bk_edit_spot spot = bk_edit_measure_spot(measure, start, BK_AFFINITY_LEFT_OF_HINT);
    const bk_edit_stretch rest = bk_edit_measure_stretch(
        measure, spot.row, start, (bk_byte){line.end});
    BK_ASSERT(line.start <= start.at);
    BK_ASSERT(start.at <= line.end);
    const bk_edit_stretch cover = {.top = spot.top,
        .left = boxes_least(spot.left, rest.right),
        .right = rest.right,
        .height = spot.height};
    frame_add(self, question->screen, BK_EDIT_BOX_COVER, &cover);
    if (!screen_has(question->screen, spot.top, spot.top + spot.height)) return;
    boxes_walk walk = {.measure = measure, .text = bk_edit_lines_get(lines, 0)};
    const bk_edit_text text = {.text = walk.text,
        .own = lines->changes,
        .own_count = 1,
        .kind = BK_EDIT_BOX_TEXT,
        .own_kind = BK_EDIT_BOX_NEW_LETTERS,
        .skip = start.at - line.start,
        .skip_width = boxes_walk_to(&walk, start.at - line.start),
        .top = spot.top,
        .left = spot.left,
        .height = spot.height,
        .width_max = UINT32_MAX};
    bk_edit_boxes_text(self, measure, &text);
}

static void make_rows(
    bk_edit_boxes *self, bk_edit_measure *measure, const bk_edit_boxes_question *question) {
    const bk_edit_lines *lines = question->edit->lines;
    old_rows rows = {.top = 0};
    if (!old_rows_find(measure, lines, &rows)) return;
    BK_ASSERT(lines->old_count <= 1U);
    BK_ASSERT(lines->new_count > lines->old_count);
    const new_place place = {.top = rows.bottom, .heights = rows.height, .from = lines->old_count};
    const bool is_before_all = lines->old_count == 0 && lines->first == 0;
    self->room.line = is_before_all ? BK_INDEX_NONE : rows.line_last;
    self->room.height = (lines->new_count - lines->old_count) * rows.height;
    rows_frame(self, measure, &place, question);
    if (lines->old_count == 1U && rows_first_is_ordered(measure, question)) {
        rows_first_whole(self, measure, question);
    } else if (lines->old_count == 1U) {
        rows_first(self, measure, question);
    }
    new_lines(self, measure, &place, question);
}

void bk_edit_boxes_make(
    bk_edit_boxes *self, bk_edit_measure *measure, const bk_edit_boxes_question *question) {
    BK_ASSERT(question->edit->lines->old_count > 0 || question->edit->lines->new_count > 0);
    BK_ASSERT(question->look <= BK_EDIT_LOOK_BESIDE);
    if (question->look == BK_EDIT_LOOK_INSERTION) {
        make_insertion(self, measure, question); // In its row, whatever the side of the line is.
        return;
    }
    const uint32_t first = self->count;
    const bk_edit_screen screen = axis_open(measure, question);
    bk_edit_boxes_question own = *question;
    own.screen = &screen;
    if (own.look == BK_EDIT_LOOK_ROWS) make_rows(self, measure, &own);
    if (own.look == BK_EDIT_LOOK_DELETION) make_deletion(self, measure, &own);
    if (own.look == BK_EDIT_LOOK_WORDS) make_words(self, measure, &own);
    if (own.look == BK_EDIT_LOOK_LINES) make_lines(self, measure, &own);
    if (own.look == BK_EDIT_LOOK_BESIDE) make_beside(self, measure, &own);
    bk_edit_boxes_turn(self, measure, first);
}

void bk_edit_boxes_spot(bk_edit_boxes *self, bk_edit_measure *measure, bk_byte place,
    bk_edit_box_kind kind, bool is_at_end) {
    BK_ASSERT(kind == BK_EDIT_BOX_MARK || kind == BK_EDIT_BOX_PLACE);
    const bk_edit_spot spot = bk_edit_measure_spot(measure, place, BK_AFFINITY_LEFT_OF_HINT);
    bk_edit_box box = {
        .top = spot.top, .left = spot.left, .height = spot.height, .kind = (uint32_t)kind};
    if (is_at_end) {
        const bk_reader reader = bk_document_reader(measure->projection->document);
        const uint32_t line = bk_reader_place(&reader, place).of[BK_SUM_BREAKS];
        const bk_byte end = {bk_reader_line(&reader, (bk_line){line}).end};
        box.left = bk_edit_measure_stretch(measure, spot.row, place, end).right;
    }
    if (kind == BK_EDIT_BOX_MARK) {
        box.top = spot.top + spot.height - 1U;
        box.left = spot.left > MARK_WIDTH / 2U ? spot.left - (MARK_WIDTH / 2U) : 0;
        box.width = MARK_WIDTH;
        box.height = MARK_HEIGHT;
    }
    BK_ASSERT(box.height > 0);
    bk_edit_boxes_add(self, &box);
}

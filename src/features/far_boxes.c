#include "features/far_boxes.h"

#include "base/assert.h"
#include "base/units.h"
#include "features/edit_boxes.h"
#include "features/edit_lines.h"
#include "features/edit_look.h"
#include "features/edit_measure.h"
#include "features/edit_piece.h"
#include "features/far_place.h"
#include "features/suggestions.h"
#include "rules/names.h"
#include "text/blocks.h"
#include "text/reader.h"
#include "view/line_walk.h"
#include "view/projection.h"
#include "view/showing.h"

#include <stdbool.h>
#include <stddef.h>
#include <stdint.h>

#define GROW_MAX 5U
#define OLD_SPANS_MAX 16U // Of one line. The ones after them have no box.
#define SEEN_TENTHS 8U    // Of the window, for the part that changes.

// The line that the window shows.
typedef struct far_text {
    bk_edit_text text;
    bk_edit_span range; // What has to be seen of it, in bytes of the line.
    bk_edit_span spans[OLD_SPANS_MAX];
} far_text;

static bool only_goes_out(const bk_edit_look_question *edit) {
    BK_ASSERT(edit->count > 0);
    BK_ASSERT(edit->lines != NULL);
    for (uint32_t index = 0; index < edit->count; index += 1) {
        if (edit->pieces[index].edit.text.size > 0) return edit->lines->new_count == 0;
    }
    return true;
}

// The bytes of a line that are read, which are the ones that a row may have. In a longer one, they
// are around the place that has to be seen.
static bk_edit_span line_part(
    const bk_reader *reader, bk_line_bytes line, uint32_t place, uint32_t bytes_max) {
    bk_edit_span part = {line.start, line.end};
    BK_ASSERT(bytes_max > 0);
    BK_ASSERT(line.start <= line.end);
    if (line.end - line.start <= bytes_max) return part;
    const uint32_t before = bytes_max / 2U;
    if (place > line.start + before) part.start = place - before;
    // Only whole letters.
    while (!bk_reader_is_place(reader, part.start)) part.start -= 1U;
    if (line.end - part.start > bytes_max) part.end = part.start + bytes_max;
    while (part.end > part.start && !bk_reader_is_place(reader, part.end)) part.end -= 1U;
    BK_ASSERT(part.start >= line.start);
    BK_ASSERT(part.end - part.start <= bytes_max);
    return part;
}

// A line of the document. It goes over the room for a row, so nothing else may be measured there.
static void text_old(
    far_text *self, bk_edit_measure *measure, const bk_far_boxes_question *question) {
    const bk_edit_look_question *edit = question->edit->edit;
    const bk_suggestion_edit *first = &edit->pieces[0].edit;
    const uint32_t line = question->is_place
                              ? bk_reader_place(edit->reader, question->place).of[BK_SUM_BREAKS]
                              : edit->lines->first;
    const uint32_t start = question->is_place ? question->place.at : first->start.at;
    const uint32_t end = question->is_place ? start : first->end.at;
    BK_ASSERT(start <= end);
    const bk_edit_span bytes = line_part(
        edit->reader, bk_reader_line(edit->reader, (bk_line){line}), start, measure->row_bytes_max);
    const uint32_t size = bytes.end - bytes.start;
    const uint64_t copied = bk_reader_copy(
        edit->reader, (bk_byte){bytes.start}, measure->row_text, size);
    BK_ASSERT(copied == size);
    BK_ASSERT(size <= measure->row_bytes_max);
    self->text.text = (bk_name){.text = measure->row_text, .size = size};
    self->text.origin = bytes.start;
    self->text.kind = BK_EDIT_BOX_TEXT_OLD;
    self->text.own_kind = BK_EDIT_BOX_OLD_LETTERS;
    self->text.own = self->spans;
    self->range = (bk_edit_span){
        start > bytes.start ? start - bytes.start : 0, end > bytes.start ? end - bytes.start : 0};
    for (uint32_t index = 0; index < edit->count && !question->is_place; index += 1) {
        const bk_suggestion_edit *piece = &edit->pieces[index].edit;
        if (self->text.own_count == OLD_SPANS_MAX || piece->start.at > bytes.end) return;
        self->spans[self->text.own_count] = (bk_edit_span){piece->start.at, piece->end.at};
        self->text.own_count += 1U;
    }
}

static void text_new(far_text *self, const bk_edit_look_question *edit) {
    const bk_edit_lines *lines = edit->lines;
    const uint32_t start = lines->starts[0];
    const bk_edit_span first = lines->changes[0];
    BK_ASSERT(lines->new_count > 0);
    BK_ASSERT(first.start <= first.end);
    self->text.text = bk_edit_lines_get(lines, 0);
    self->text.origin = start;
    self->text.kind = BK_EDIT_BOX_TEXT;
    self->text.own_kind = BK_EDIT_BOX_NEW_LETTERS;
    self->text.own = lines->changes;
    self->text.own_count = edit->count;
    self->range = (bk_edit_span){
        first.start > start ? first.start - start : 0, first.end > start ? first.end - start : 0};
}

static bool is_in_name(uint8_t letter) {
    const uint32_t lower = letter | 0x20U;
    BK_ASSERT(lower >= 0x20U);
    BK_ASSERT(lower <= UINT8_MAX);
    return (lower >= 'a' && lower <= 'z') || (letter >= '0' && letter <= '9') || letter == '_';
}

static bool is_blank_at(bk_name text, uint32_t at) {
    BK_ASSERT(text.text != NULL || text.size == 0);
    BK_ASSERT(at <= text.size);
    return at < text.size && (text.text[at] == ' ' || text.text[at] == '\t');
}

// The letters that a range touches. A part of one is no letter of the text: it has no width of its
// own, and alone it may be wider than all of it.
static bk_edit_span range_whole(bk_name text, bk_edit_span range) {
    uint32_t start = 0;
    BK_ASSERT(range.start <= range.end);
    BK_ASSERT(range.end <= text.size);
    while (start < range.start) {
        const uint32_t bytes = bk_line_letter_bytes(&text.text[start], text.size - start);
        if (bytes > range.start - start) break;
        start += bytes;
    }
    uint32_t end = start;
    while (end < range.end) end += bk_line_letter_bytes(&text.text[end], text.size - end);
    BK_ASSERT(start <= range.start);
    BK_ASSERT(end <= text.size);
    return (bk_edit_span){start, end};
}

// `growUntilVariableBoundaries`, with its letter more at the end.
static bk_edit_span range_grow(bk_name text, bk_edit_span range) {
    uint32_t start = range.start < text.size ? range.start : text.size;
    uint32_t end = range.end < text.size ? range.end : text.size;
    const uint32_t start_max = start;
    const uint32_t end_min = end;
    while (start > 0 && start < text.size && is_in_name(text.text[start]) &&
           !is_blank_at(text, start - 1U) && start_max - start < GROW_MAX) {
        start -= 1U;
    }
    while (end > 0 && end < text.size && is_in_name(text.text[end - 1U]) &&
           !is_blank_at(text, end) && end - end_min <= GROW_MAX) {
        end += 1U;
    }
    BK_ASSERT(start <= start_max);
    BK_ASSERT(end >= end_min);
    return range_whole(text, (bk_edit_span){start, end});
}

static uint32_t far_pixels(bk_edit_measure *measure, bk_name text, uint32_t bytes) {
    const bk_name part = {.text = text.text, .size = bytes};
    BK_ASSERT(bytes <= text.size);
    BK_ASSERT(measure->units > 0);
    return bk_pixels_of(bk_edit_measure_text(measure, part, 0), measure->units);
}

// The lines around the one of the window. A folded one has no height, as in Monaco.
static uint32_t far_lines(
    bk_edit_measure *measure, const bk_reader *reader, uint32_t line, bk_far_line *lines) {
    const uint32_t last = bk_reader_end(reader).of[BK_SUM_BREAKS];
    const uint32_t first = line > BK_FAR_LINES_AROUND ? line - BK_FAR_LINES_AROUND : 0;
    const uint32_t end = last - line > BK_FAR_LINES_AROUND ? line + BK_FAR_LINES_AROUND : last;
    BK_ASSERT(line <= last);
    uint32_t count = 0;
    for (uint32_t index = first; index <= end; index += 1) {
        bk_far_line own = {.line = index};
        if (bk_projection_is_seen(measure->projection, (bk_line){index})) {
            const bk_edit_rows rows = bk_edit_measure_line(measure, index);
            own.top = rows.top;
            own.height = (uint32_t)(rows.bottom - rows.top);
            own.width = bk_edit_measure_widest(measure, index, index + 1U);
        } else if (count == 0) {
            continue;
        } else {
            own.top = lines[count - 1U].top + lines[count - 1U].height;
        }
        lines[count] = own;
        count += 1U;
    }
    BK_ASSERT(count > 0);
    return count;
}

// The first letter that is whole in the window.
static void text_skip(far_text *self, bk_edit_measure *measure, uint32_t scrolled) {
    bk_edit_text *text = &self->text;
    BK_ASSERT(text->skip == 0);
    BK_ASSERT(measure->units > 0);
    while (
        text->skip < text->text.size && bk_pixels_of(text->skip_width, measure->units) < scrolled) {
        const bk_name rest = {
            .text = &text->text.text[text->skip], .size = text->text.size - text->skip};
        const uint32_t bytes = bk_line_letter_bytes(rest.text, rest.size);
        text->skip_width += bk_edit_measure_text(
            measure, (bk_name){.text = rest.text, .size = bytes}, text->skip_width);
        text->skip += bytes;
    }
}

static bool far_make(
    bk_edit_boxes *self, bk_edit_measure *measure, const bk_far_boxes_question *question) {
    const bk_edit_look_question *edit = question->edit->edit;
    const bk_edit_screen *screen = question->edit->screen;
    bk_far_line lines[BK_FAR_LINES_MAX];
    const uint32_t count = far_lines(measure, edit->reader, question->line, lines);
    far_text shown = {.range = {.start = 0}};
    if (question->is_place || only_goes_out(edit)) {
        text_old(&shown, measure, question);
    } else {
        text_new(&shown, edit);
    }
    const bk_name text = shown.text.text;
    const bk_far_question asked = {.lines = lines,
        .count = count,
        .line = question->line,
        .width = screen->width,
        .width_all = screen->width_all,
        .preview_width = far_pixels(measure, text, text.size),
        .preview_height = measure->projection->row_height};
    bk_far_place place = {.top = 0};
    BK_ASSERT(asked.preview_height > 0);
    if (!bk_far_place_of(&asked, &place)) return false;
    const bk_edit_box frame = {.top = place.top,
        .left = place.left,
        .width = place.width,
        .height = place.height,
        .kind = BK_EDIT_BOX_FAR};
    bk_edit_boxes_add(self, &frame);
    BK_ASSERT(place.width > 2U * BK_FAR_MARGIN);
    const uint32_t inside = place.width - (2U * BK_FAR_MARGIN);
    const bk_edit_span range = range_grow(text, shown.range);
    const uint32_t start = far_pixels(measure, text, range.start);
    const uint32_t end = far_pixels(measure, text, range.end);
    const uint32_t most = start + (inside * SEEN_TENTHS / 10U);
    uint32_t blanks = 0;
    while (is_blank_at(text, blanks)) blanks += 1U;
    const uint32_t scrolled = bk_far_reveal(
        far_pixels(measure, text, blanks), inside, start, end < most ? end : most);
    text_skip(&shown, measure, scrolled);
    const uint32_t skipped = bk_pixels_of(shown.text.skip_width, measure->units);
    const uint32_t moved = skipped > scrolled ? skipped - scrolled : 0;
    if (moved >= inside) return true;
    shown.text.top = place.top + BK_FAR_MARGIN;
    shown.text.left = place.left + BK_FAR_MARGIN + moved;
    shown.text.height = measure->projection->row_height;
    shown.text.width_max = inside - moved;
    bk_edit_boxes_text(self, measure, &shown.text);
    return true;
}

bool bk_far_boxes_make(
    bk_edit_boxes *self, bk_edit_measure *measure, const bk_far_boxes_question *question) {
    const bk_reader *reader = question->edit->edit->reader;
    const uint32_t first = self->count;
    BK_ASSERT(measure->axis == 0);
    BK_ASSERT(bk_projection_is_seen(measure->projection, (bk_line){question->line}));
    if (measure->order != NULL && bk_edit_measure_is_from_right(measure, question->line)) {
        bk_far_line lines[BK_FAR_LINES_MAX];
        const uint32_t count = far_lines(measure, reader, question->line, lines);
        uint32_t axis = question->edit->screen->width;
        for (uint32_t index = 0; index < count; index += 1) {
            if (lines[index].width > axis) axis = lines[index].width;
        }
        measure->axis = axis > 0 ? axis : 1U;
    }
    const bool is_made = far_make(self, measure, question);
    bk_edit_boxes_turn(self, measure, first);
    return is_made;
}

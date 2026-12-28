#include "view/projection_model.h"

#include "base/arena.h"
#include "base/result.h"
#include "base/tree_nodes.h"
#include "base/units.h"
#include "blinky.h"
#include "edit/rows.h"
#include "odd.h"
#include "test.h"
#include "text/app.h"
#include "text/blocks.h"
#include "text/change.h"
#include "text/document.h"
#include "text/edit.h"
#include "text/line_edits.h"
#include "text/marks.h"
#include "text/positions.h"
#include "text/reader.h"
#include "text/room.h"
#include "view/heights.h"
#include "view/hints.h"
#include "view/line_opening.h"
#include "view/line_rows.h"
#include "view/line_walk.h"
#include "view/long_lines.h"
#include "view/model_counts.h"
#include "view/model_fonts.h"
#include "view/projection.h"
#include "view/row_places.h"
#include "view/spans.h"
#include "view/spans_check.h"
#include "view/vertical.h"
#include "view/widths.h"
#include "view/wrapping.h"
#include "view/zone_place.h"

#include <stdalign.h>
#include <stdbool.h>
#include <stddef.h>
#include <stdint.h>
#include <string.h>

#define MODEL_TEXT_MAX 3000U
#define MODEL_LINES_MAX 256U
#define MODEL_TEXTS 8U      // How many times the text of a session with commands is repeated.
#define MODEL_EDITS_MAX 8U  // The document of `app.c` tells so many changes one by one.
#define MODEL_EDIT_BYTES 4U // Of each one, at most.
#define MODEL_ROWS_MAX 8192U
#define MODEL_HINTS_MAX 12U
#define MODEL_MEMORY_BYTES (1U << 20U)
#define MODEL_ZONES_MAX 10U
#define MODEL_TALL_MAX 6U
#define MODEL_BOXES_MAX (MODEL_ROWS_MAX + MODEL_ZONES_MAX)
#define NARROW MODEL_NARROW
#define MODEL_LETTERS_MAX 700U

typedef struct source {
    const uint8_t *bytes;
    uint32_t count;
    uint32_t at;
} source;

typedef struct model_zone {
    bk_mark mark;
    bk_zone_options options;
    uint32_t turn;
} model_zone;

typedef struct model_tall {
    bk_mark mark;
    uint32_t parts;
} model_tall;

// Everything that is seen, from the top.
typedef struct model_box {
    bk_box box;
    uint32_t row;  // Of the view. In a zone, the next one.
    uint32_t zone; // Its place in the list of the model, or `BK_NO_ZONE`.
} model_box;

typedef struct model {
    app_memory memory;
    bk_document *document;
    bk_projection projection;
    bk_line_rules rules;
    bk_widths widths; // What the app said of its fonts, when it has them.
    uint32_t fonts;
    uint32_t bytes;
    uint32_t lines;
    bool has_commands; // Also over many lines, and undoes them.
    bool has_heights;  // Without them, a command does more things at once.
    uint8_t hidden_by[MODEL_LINES_MAX];
    uint32_t first_row[MODEL_LINES_MAX + 1U];
    bk_mark hints[MODEL_HINTS_MAX];
    uint32_t hints_count;
    model_zone zones[MODEL_ZONES_MAX];
    uint32_t zones_count;
    model_tall tall[MODEL_TALL_MAX];
    uint32_t tall_count;
    uint32_t turns;
    uint32_t row_height;
    uint32_t boxes_count;
    bk_long_limits long_limits;
    model_counts *counts;
} model;

// The rows of a line, all of them.
typedef struct model_line {
    bk_line_rows rows;
    uint32_t start;
    uint32_t end;
    uint64_t start_width;
} model_line;

static alignas(BK_ARENA_ALIGNMENT_BYTES_MAX) uint8_t memory_of_projection[MODEL_MEMORY_BYTES];
static bk_wrapping_cut cuts[MODEL_ROWS_MAX];
static bk_row_hint row_hints[MODEL_HINTS_MAX];
static model_box boxes[MODEL_BOXES_MAX];

static alignas(BK_ARENA_ALIGNMENT_BYTES_MAX) uint8_t memory_of_widths[1U << 17U];

static uint32_t source_take(source *from, uint32_t limit) {
    TEST_CHECK(limit > 0);
    uint32_t value = 0;
    for (uint32_t step = 0; step < 2; step += 1) {
        const uint8_t byte = from->at < from->count ? from->bytes[from->at] : 0;
        value = (value << 8U) | byte;
        from->at += 1;
    }
    return value % limit;
}

static bk_affinity affinity_take(source *from) {
    const uint32_t value = source_take(from, BK_AFFINITY_RIGHT_OF_HINT + 1U);
    return (bk_affinity)value;
}

static bool widths_give(model *self) {
    return model_fonts_give(&self->projection, self->fonts);
}

// A byte that is not inside of a letter.
static uint32_t letter_take(const model *self, source *from) {
    const bk_reader reader = bk_document_reader(self->document);
    uint32_t byte = source_take(from, self->bytes + 1U);
    while (!bk_reader_is_place(&reader, byte)) byte -= 1;
    return byte;
}

// Whether the rows of some lines may be a guess for some time.
static bool has_guesses(const model *self) {
    return self->long_limits.parts_max > 0 && self->long_limits.exact_bytes < MODEL_TEXT_MAX;
}

// The widths that the walk of the model misses. The projection may have not got to them yet.
static void widths_give_all(model *self, const bk_line_source *line) {
    if (line->rules->letter_widths == NULL || line->rules->row_width == 0) return;
    bool is_rough = true;
    while (is_rough) {
        bk_line_walk walk = bk_line_walk_begin(line);
        bk_wrapping_cut cut;
        while (bk_line_walk_next(line, &walk, UINT32_MAX, &cut)) continue;
        is_rough = walk.is_rough;
        const bk_letter_width *letter = bk_widths_missing(&self->widths, NULL);
        if (letter == NULL) continue;
        bk_letter_width given = *letter;
        given.width = model_fonts_width(self->fonts, letter);
        TEST_CHECK(bk_projection_widths_set(&self->projection, &given, 1) == BK_OK);
    }
}

static model_line line_read(model *self, uint32_t line) {
    const bk_reader reader = bk_document_reader(self->document);
    const bool is_asking = self->rules.letter_widths != NULL && !has_guesses(self);
    while (is_asking && self->hidden_by[line] == 0) {
        (void)bk_projection_line_rows(&self->projection, (bk_line){line});
        if (!widths_give(self)) break;
    }
    const bk_line_source from = line_opening(
        &self->rules, &reader, &self->projection.hints, (bk_line){line});
    if (!is_asking) widths_give_all(self, &from);
    uint32_t before = 0;
    for (uint32_t index = 0; index < from.places_count; index += 1) {
        const bk_hint_entry *entry = bk_hints_entry(from.hints, from.places[index].index);
        row_hints[index] = (bk_row_hint){.at = from.places[index].at - from.start,
            .before = before,
            .bytes = entry->bytes,
            .stops = (bk_hint_stops)entry->stops};
        before += entry->bytes;
    }
    uint32_t count = 0;
    if (self->rules.row_width > 0) {
        bk_line_walk walk = bk_line_walk_begin(&from);
        while (bk_line_walk_next(&from, &walk, UINT32_MAX, &cuts[count])) {
            count += 1;
            TEST_CHECK(count < MODEL_ROWS_MAX);
        }
    }
    cuts[count] = (bk_wrapping_cut){.at = from.end - from.start + before};
    return (model_line){
        .rows = {.hints = row_hints,
            .cuts = cuts,
            .hints_count = from.places_count,
            .rows_count = count + 1U},
        .start = from.start,
        .end = from.end,
        .start_width = from.wrapping.start_width,
    };
}

// Whether the rows of a line are the right ones, and not a guess. With `is_open`, looking at it
// does not open it either, so another one does not have to leave.
static bool line_is_right(model *self, uint32_t line, bool is_open) {
    if (!has_guesses(self) || self->hidden_by[line] > 0) return true;
    const bk_reader reader = bk_document_reader(self->document);
    bk_projection *projection = &self->projection;
    const bk_line_source from = line_opening(
        &self->rules, &reader, &projection->hints, (bk_line){line});
    if (self->rules.row_width == 0) return true;
    const uint32_t bytes = from.end - from.start + from.hint_bytes;
    if (bytes < self->long_limits.line_bytes) return true;
    if (bytes <= self->long_limits.exact_bytes && !is_open) return true;
    for (uint32_t index = 0; index < BK_LONG_LINES; index += 1) {
        const bk_long_line *own = &projection->long_lines.lines[index];
        if (own->used == 0 || own->line != line) continue;
        return bk_long_line_is_exact(own) && bk_long_line_is_of(own, &from);
    }
    return false;
}

static bool lines_are_right(model *self) {
    for (uint32_t line = 0; line < self->lines; line += 1) {
        if (!line_is_right(self, line, true)) return false;
    }
    return true;
}

// What a long line says that is right has to be so at any time, and the rest has to be in order.
static void long_line_check(model *self, const bk_long_line *own) {
    TEST_CHECK(own->line < self->lines);
    TEST_CHECK(own->count > 0 && own->count <= own->count_max);
    TEST_CHECK(own->exact <= own->count);
    uint32_t rows = 0;
    for (uint32_t part = 0; part < own->count; part += 1) {
        rows += own->rows_of[part];
        TEST_CHECK(own->rows_of[part] > 0);
        if (part > 0) TEST_CHECK(own->starts[part] > own->starts[part - 1U]);
    }
    TEST_CHECK(own->rows == rows);
    const bk_reader reader = bk_document_reader(self->document);
    const bk_line_source from = line_opening(
        &self->rules, &reader, &self->projection.hints, (bk_line){own->line});
    TEST_CHECK(own->text_bytes == from.end - from.start);
    if (self->rules.row_width == 0 || !bk_long_line_is_of(own, &from)) return;
    const model_line line = line_read(self, own->line);
    uint32_t row = 0;
    for (uint32_t part = 0; part < own->exact; part += 1) {
        TEST_CHECK(own->starts[part] == (row == 0 ? 0 : line.rows.cuts[row - 1U].at));
        TEST_CHECK(own->widths[part] == (row == 0 ? 0 : line.rows.cuts[row - 1U].width));
        row += own->rows_of[part];
        TEST_CHECK(row <= line.rows.rows_count);
    }
    if (own->exact == own->count) TEST_CHECK(row == line.rows.rows_count);
}

static void long_lines_check(model *self) {
    for (uint32_t index = 0; index < BK_LONG_LINES; index += 1) {
        const bk_long_line *own = &self->projection.long_lines.lines[index];
        if (own->used > 0) long_line_check(self, own);
    }
}

// The first row of each line, and at the end how many there are.
static void rows_count(model *self) {
    uint32_t rows = 0;
    for (uint32_t line = 0; line < self->lines; line += 1) {
        self->first_row[line] = rows;
        if (self->hidden_by[line] == 0) rows += line_read(self, line).rows.rows_count;
    }
    self->first_row[self->lines] = rows;
}

static uint32_t seen_count(const model *self) {
    uint32_t count = 0;
    for (uint32_t line = 0; line < self->lines; line += 1)
        count += self->hidden_by[line] > 0 ? 0 : 1;
    return count;
}

// If everything is measured, the numbers of the rows are the ones of the model too.
static void place_check(model *self, source *from, bool is_measured) {
    const bk_reader reader = bk_document_reader(self->document);
    const uint32_t byte = letter_take(self, from);
    const bk_affinity affinity = affinity_take(from);
    const uint32_t line = bk_reader_place(&reader, (bk_byte){byte}).of[BK_SUM_BREAKS];
    bk_view_place place;
    uint32_t seen = line;
    while (seen > 0 && self->hidden_by[seen] > 0) seen -= 1;
    const bool is_right = line_is_right(self, seen, false);
    do {
        place = bk_projection_place_of(&self->projection, (bk_byte){byte}, affinity);
    } while (widths_give(self));
    if (self->hidden_by[seen] > 0) {
        TEST_CHECK(place.row == 0 && place.at == 0);
        return;
    }
    const uint32_t first = is_measured ? self->first_row[seen] : 0;
    const model_line own = line_read(self, seen);
    // Inside of a line break, it is the end of its line.
    uint32_t at = own.end;
    if (seen == line && byte < own.end) at = byte;
    const bk_row_place expected = row_places_place(&own.rows, at - own.start, affinity);
    if (is_right) TEST_CHECK(place.at == expected.at);
    if (is_measured) TEST_CHECK(place.row == first + expected.row);
    // What it answers is a row that is there, also if there are guesses before it.
    const bk_view_row row = bk_projection_row(&self->projection, place.row);
    TEST_CHECK(row.row == place.row);
    TEST_CHECK(row.line == seen);
    TEST_CHECK(place.at <= row.bytes);
    if (!is_right) {
        TEST_CHECK(bk_projection_text_at(&self->projection, place).at == at);
        return;
    }
    TEST_CHECK(row.row_in_line == expected.row);
}

static void row_check(model *self, source *from, bool is_measured) {
    const uint32_t part = source_take(from, 65535);
    uint32_t rows = 0;
    uint32_t asked = 0;
    bk_view_row row;
    do {
        rows = bk_projection_rows(&self->projection);
        asked = part % rows;
        row = bk_projection_row(&self->projection, asked);
    } while (widths_give(self));
    TEST_CHECK(self->hidden_by[row.line] == 0);
    if (!line_is_right(self, row.line, false)) {
        // The same row again, now that it is counted.
        const bk_view_row again = bk_projection_row(&self->projection, row.row);
        TEST_CHECK(again.line == row.line && again.bytes == row.bytes);
        TEST_CHECK(again.row_in_line == row.row_in_line && again.is_last == row.is_last);
        return;
    }
    if (is_measured) {
        TEST_CHECK(rows == self->first_row[self->lines]);
        TEST_CHECK(row.row == asked);
        TEST_CHECK(row.row == self->first_row[row.line] + row.row_in_line);
    }
    const model_line own = line_read(self, row.line);
    TEST_CHECK(row.row_in_line < own.rows.rows_count);
    TEST_CHECK(row.is_last == (row.row_in_line + 1U == own.rows.rows_count));
    TEST_CHECK(row.start_width == (row.row_in_line > 0 ? own.start_width : 0));
    TEST_CHECK(row.bytes == row_places_bytes(&own.rows, row.row_in_line));

    const uint32_t at = source_take(from, row.bytes + 3U);
    const bk_row_place inside = {.row = row.row_in_line, .at = at < row.bytes ? at : row.bytes};
    const bk_view_place place = {.row = row.row, .at = at};
    const bk_byte byte = bk_projection_text_at(&self->projection, place);
    TEST_CHECK(byte.at == own.start + row_places_text_at(&own.rows, inside));
    const bk_affinity affinity = affinity_take(from);
    const bk_view_place stop = bk_projection_stop(&self->projection, place, affinity);
    const bk_row_place expected = row_places_stop(&own.rows, inside, affinity);
    TEST_CHECK(stop.row == row.row - row.row_in_line + expected.row);
    TEST_CHECK(stop.at == expected.at);
}

static void box_add(model *self, uint32_t height, uint32_t row, uint32_t zone) {
    TEST_CHECK(self->boxes_count < MODEL_BOXES_MAX);
    uint64_t top = 0;
    if (self->boxes_count > 0) {
        const bk_box *before = &boxes[self->boxes_count - 1U].box;
        top = before->top + before->height;
    }
    boxes[self->boxes_count] = (model_box){
        .box = {.top = top, .height = height}, .row = row, .zone = zone};
    self->boxes_count += 1;
}

static uint32_t parts_height(const model *self, uint32_t parts) {
    const uint64_t height = (((uint64_t)parts * self->row_height) + (BK_ROW_PARTS / 2U)) /
                            BK_ROW_PARTS;
    return (uint32_t)height;
}

static bool zone_is_seen(const model *self, const model_zone *zone, const model_line *own,
    uint32_t line, uint32_t place) {
    if (zone->options.is_in_hidden) return true;
    const bool is_next = place == own->end && line + 1U < self->lines;
    return self->hidden_by[is_next ? line + 1U : line] == 0;
}

// The zones that go after a row of a line, or the ones before everything if there is no line. The
// smallest one that was not added yet, each time.
static void zones_add(
    model *self, const model_line *own, uint32_t line, uint32_t row, uint32_t row_next) {
    bool is_added[MODEL_ZONES_MAX] = {false};
    for (uint32_t turn = 0; turn < self->zones_count; turn += 1) {
        uint32_t best = BK_NO_ZONE;
        for (uint32_t index = 0; index < self->zones_count; index += 1) {
            const model_zone *zone = &self->zones[index];
            const uint32_t place =
                bk_marks_range(&self->projection.heights.zones, zone->mark).start;
            if (is_added[index] || zone->options.is_first != (own == NULL)) continue;
            if (own != NULL) {
                if (place < own->start || place > own->end) continue;
                const bk_affinity affinity = (bk_affinity)zone->options.affinity;
                const uint32_t at = row_places_place(&own->rows, place - own->start, affinity).row;
                if (self->hidden_by[line] == 0 && at != row) continue;
            }
            if (best == BK_NO_ZONE) {
                best = index;
                continue;
            }
            const model_zone *other = &self->zones[best];
            const bool is_equal = zone->options.ordinal == other->options.ordinal;
            if (is_equal ? zone->turn < other->turn
                         : zone->options.ordinal < other->options.ordinal) {
                best = index;
            }
        }
        if (best == BK_NO_ZONE) return;
        is_added[best] = true;
        const model_zone *zone = &self->zones[best];
        const uint32_t place = bk_marks_range(&self->projection.heights.zones, zone->mark).start;
        uint32_t height = zone->options.height;
        if (zone->options.is_in_rows) height = parts_height(self, height);
        if (own != NULL && !zone_is_seen(self, zone, own, line, place)) height = 0;
        box_add(self, height, row_next, best);
    }
}

static uint32_t row_height_of(const model *self, const model_line *own, uint32_t row) {
    uint32_t height = 0;
    for (uint32_t index = 0; index < self->tall_count; index += 1) {
        const model_tall *tall = &self->tall[index];
        const bk_mark_range range = bk_marks_range(&self->projection.heights.tall, tall->mark);
        if (range.end < own->start || range.start > own->end) continue;
        const bk_affinity left = range.start == range.end ? BK_AFFINITY_LEFT : BK_AFFINITY_RIGHT;
        uint32_t first = 0;
        uint32_t last = own->rows.rows_count - 1U;
        if (range.start > own->start) {
            first = row_places_place(&own->rows, range.start - own->start, left).row;
        }
        if (range.end < own->end) {
            last = row_places_place(&own->rows, range.end - own->start, BK_AFFINITY_LEFT).row;
        }
        const uint32_t parts = parts_height(self, tall->parts);
        if (row >= first && row <= last && parts > height) height = parts;
    }
    return height > 0 ? height : self->row_height;
}

static void boxes_fill(model *self) {
    self->boxes_count = 0;
    zones_add(self, NULL, 0, 0, 0);
    uint32_t row = 0;
    for (uint32_t line = 0; line < self->lines; line += 1) {
        const model_line own = line_read(self, line);
        if (self->hidden_by[line] > 0) {
            zones_add(self, &own, line, 0, row);
            continue;
        }
        for (uint32_t index = 0; index < own.rows.rows_count; index += 1) {
            box_add(self, row_height_of(self, &own, index), row, BK_NO_ZONE);
            row += 1;
            zones_add(self, &own, line, index, row);
        }
    }
}

static bool box_is_equal(const bk_box *left, const bk_box *right) {
    return left->top == right->top && left->height == right->height;
}

// What is at a height, found by going over everything.
static void height_check(model *self, uint64_t height) {
    const bk_vertical_spot spot = bk_vertical_at(&self->projection, height);
    const uint32_t row_last = bk_projection_rows(&self->projection) - 1U;
    uint32_t at = 0;
    while (at < self->boxes_count && boxes[at].box.top + boxes[at].box.height <= height) at += 1;
    if (at == self->boxes_count) {
        TEST_CHECK(spot.row == row_last && spot.zone == BK_NO_ZONE);
        return;
    }
    const model_box *expected = &boxes[at];
    TEST_CHECK(box_is_equal(&spot.box, &expected->box));
    TEST_CHECK(spot.row == (expected->row < row_last ? expected->row : row_last));
    const uint32_t zone = expected->zone == BK_NO_ZONE ? BK_NO_ZONE
                                                       : self->zones[expected->zone].mark.index;
    TEST_CHECK(spot.zone == zone);
}

static void heights_check(model *self, source *from) {
    boxes_fill(self);
    TEST_CHECK(self->boxes_count > 0);
    TEST_CHECK(self->boxes_count <= MODEL_BOXES_MAX);
    const model_box *last = &boxes[self->boxes_count - 1U];
    const uint64_t total = last->box.top + last->box.height;
    TEST_CHECK(bk_vertical_height(&self->projection) == total);
    const model_box *any = &boxes[source_take(from, self->boxes_count)];
    bk_box box;
    if (any->zone == BK_NO_ZONE) {
        box = bk_vertical_row(&self->projection, any->row);
        TEST_CHECK(box_is_equal(&box, &any->box));
    }
    for (uint32_t index = 0; index < self->boxes_count; index += 1) {
        if (boxes[index].zone == BK_NO_ZONE) continue;
        box = zone_place(&self->projection, self->zones[boxes[index].zone].mark);
        // Nothing is at the height of a zone that has none.
        TEST_CHECK(box.height == boxes[index].box.height);
        TEST_CHECK(box.height == 0 || box.top == boxes[index].box.top);
        height_check(self, boxes[index].box.top);
    }
    height_check(self, any->box.top);
    height_check(self, any->box.top + any->box.height - (any->box.height > 0 ? 1U : 0U));
    height_check(self, (uint64_t)source_take(from, 65535) * total / 65000U);
}

static void model_check(model *self, source *from) {
    const bk_spans *spans = &self->projection.spans;
    TEST_CHECK(bk_spans_total(spans).lines == self->lines);
    spans_check(spans);
    for (uint32_t line = 0; line < self->lines; line += 1) {
        const bool is_seen = bk_projection_is_seen(&self->projection, (bk_line){line});
        TEST_CHECK(is_seen == (self->hidden_by[line] == 0));
    }
    const uint32_t steps = source_take(from, 4);
    bool is_measured = false;
    for (uint32_t step = 0; step < steps && !is_measured; step += 1) {
        is_measured = !bk_projection_step(&self->projection);
        if (widths_give(self)) is_measured = false;
    }
    // One of each two times, all of it.
    if (source_take(from, 2) == 0) {
        uint32_t turns = 0;
        while (bk_projection_step(&self->projection)) turns = widths_give(self) ? 0U : turns + 1U;
        // Each one has a line, or some rows of a long one.
        uint32_t turns_max = self->lines;
        if (self->long_limits.parts_max > 0) turns_max += self->lines + BK_LONG_LINES;
        if (has_guesses(self)) turns_max += 4U * self->bytes;
        TEST_CHECK(turns <= turns_max);
        // The last lines may have been the ones with letters without a width.
        while (widths_give(self)) {
            while (bk_projection_step(&self->projection)) (void)widths_give(self);
        }
        is_measured = true;
    }
    long_lines_check(self);
    // With too many long lines, some of them are a guess again when somebody looks at others.
    is_measured = is_measured && lines_are_right(self);
    if (is_measured) {
        rows_count(self);
        heights_check(self, from);
        model_counts_rebuilt(self->counts);
        model_counts_add(self->counts, "compared: lines, all of the view", self->lines);
        model_counts_add(
            self->counts, "compared: rows, all of the view", self->first_row[self->lines]);
    } else {
        // A guess, but one that agrees with itself.
        const uint64_t height = (uint64_t)source_take(from, 65535) * 8U;
        bk_vertical_spot spot;
        bk_box box;
        do {
            spot = bk_vertical_at(&self->projection, height);
            if (spot.zone == BK_NO_ZONE) box = bk_vertical_row(&self->projection, spot.row);
        } while (widths_give(self));
        if (spot.zone == BK_NO_ZONE) {
            TEST_CHECK(box_is_equal(&box, &spot.box));
        }
    }
    for (uint32_t turn = 0; turn < 3; turn += 1) {
        place_check(self, from, is_measured);
        row_check(self, from, is_measured);
    }
    long_lines_check(self);
}

// The lines of a change are as the one that they come from. The document tells so few changes one
// by one, in the order that they were done.
static void text_follow(model *self) {
    const bk_document *document = self->document;
    TEST_CHECK(document->changes_count <= MODEL_EDITS_MAX);
    for (uint32_t index = 0; index < document->changes_count; index += 1) {
        const bk_change *change = &document->changes[index];
        const uint32_t first = change->start.of[BK_SUM_BREAKS];
        const uint32_t last = change->end_old.of[BK_SUM_BREAKS];
        const uint32_t last_new = change->end_new.of[BK_SUM_BREAKS];
        const uint32_t kept = self->lines - last - 1U;
        TEST_CHECK(last_new + 1U + kept <= MODEL_LINES_MAX);
        memmove(&self->hidden_by[last_new + 1U], &self->hidden_by[last + 1U], kept);
        for (uint32_t line = first + 1U; line <= last_new; line += 1) {
            self->hidden_by[line] = self->hidden_by[first];
        }
        self->lines = last_new + 1U + kept;
        if (seen_count(self) == 0) memset(self->hidden_by, 0, sizeof(self->hidden_by));
    }
    const bk_reader after = bk_document_reader(document);
    TEST_CHECK(self->lines == bk_line_count(&after));
    self->bytes = bk_reader_end(&after).of[BK_SUM_BYTES];
}

static void text_change(model *self, source *from) {
    static const char *const words[] = {"", "a", "word and ", "\n", "one\ntwo\n\n", "\t  if (x) ",
        "\xE4\xBD\xA0\xE5\xA5\xBD", "\r\n", "long_name_that_is_cut_somewhere_in_the_middle",
        "\n    a\n    b\n", "\xF0\x9F\x91\xA9\xE2\x80\x8D\xF0\x9F\x91\xA7", "\xCC\x81"};
    static char text[1024];
    const uint32_t count = 12U + odd_texts_count;
    const uint32_t kind = source_take(from, count + 4U);
    const char *word = kind < count ? odd_word(words, 12, kind) : text;
    if (kind >= count) {
        // More rows than the ones that are looked at together.
        memset(text, kind == count ? ' ' : 'x', sizeof(text) - 1U);
        text[sizeof(text) - 1U] = 0;
    }
    const uint32_t start = letter_take(self, from);
    uint32_t bytes = source_take(from, 4) == 0 ? source_take(from, 400) : source_take(from, 6);
    if (bytes > self->bytes - start) bytes = self->bytes - start;
    const uint32_t word_bytes = (uint32_t)strlen(word);
    if (self->bytes - bytes + word_bytes > MODEL_TEXT_MAX) return;
    if (self->lines + 8U > MODEL_LINES_MAX) word = "";

    const bk_reader before = bk_document_reader(self->document);
    while (!bk_reader_is_place(&before, start + bytes)) bytes -= 1;
    const uint32_t end = start + bytes;
    const uint64_t version = self->document->version;
    app_edit(self->document, start, end, word);
    if (self->document->version != version) text_follow(self);
}

// A command over many lines, as an indent.
static void lines_change(model *self, source *from) {
    if (self->lines + MODEL_EDITS_MAX > MODEL_LINES_MAX) return;
    if (self->bytes + (MODEL_EDITS_MAX * MODEL_EDIT_BYTES) > MODEL_TEXT_MAX) return;
    blk_edit edits[MODEL_EDITS_MAX];
    test_random random = {.state = 1U + source_take(from, 65536)};
    const uint32_t count = line_edits(self->document, &random, edits, MODEL_EDITS_MAX);
    const bk_edit_batch batch = {.edits = edits, .count = count, .forgets = true};
    const uint64_t version = self->document->version;
    bk_answer answer;
    TEST_CHECK(bk_document_edit(self->document, &batch, &answer) == BK_OK);
    if (self->document->version != version) text_follow(self);
}

static void text_undo(model *self, source *from) {
    bk_answer answer;
    const bk_result result = source_take(from, 3) == 0 ? bk_document_redo(self->document, &answer)
                                                       : bk_document_undo(self->document, &answer);
    TEST_CHECK(result == BK_OK || result == BK_NOTHING_TO_DO);
    if (result == BK_OK) text_follow(self);
}

static void lines_hide(model *self, source *from, bool is_hidden) {
    const uint32_t line = source_take(from, self->lines);
    // Mostly the app, so that the ranges are often of one.
    const uint32_t by = source_take(from, 4) == 0 ? BK_HIDDEN_BY_FOLDS : BK_HIDDEN_BY_APP;
    uint32_t count = source_take(from, 9);
    if (count > self->lines - line) count = self->lines - line;
    uint8_t before[MODEL_LINES_MAX];
    memcpy(before, self->hidden_by, sizeof(before));
    for (uint32_t index = line; index < line + count; index += 1) {
        const uint32_t was = before[index];
        self->hidden_by[index] = (uint8_t)(is_hidden ? was | by : was & ~by);
    }
    bk_projection *projection = &self->projection;
    if (!is_hidden) {
        TEST_CHECK(bk_projection_show(projection, (bk_line){line}, count, by) == BK_OK);
        return;
    }
    const bool is_allowed = seen_count(self) > 0;
    const bk_result result = bk_projection_hide(projection, (bk_line){line}, count, by);
    TEST_CHECK(result == (is_allowed ? BK_OK : BK_INVALID));
    if (!is_allowed) memcpy(self->hidden_by, before, sizeof(before));
}

static void hint_change(model *self, source *from) {
    static const char *const words[] = {"", ": int", "a long hint with words ", "x"};
    if (self->hints_count == MODEL_HINTS_MAX || source_take(from, 3) == 0) {
        if (self->hints_count == 0) return;
        const uint32_t index = source_take(from, self->hints_count);
        bk_projection_hint_remove(&self->projection, self->hints[index]);
        self->hints_count -= 1;
        self->hints[index] = self->hints[self->hints_count];
        return;
    }
    const char *word = words[source_take(from, 4)];
    const uint32_t width = source_take(from, 3) == 0 || word[0] == 0 ? 3U * NARROW : 0;
    const uint32_t one = letter_take(self, from);
    const uint32_t other = source_take(from, 2) == 0 ? one : letter_take(self, from);
    const bk_mark_range range = {
        .start = one < other ? one : other, .end = one < other ? other : one};
    const uint32_t stops = source_take(from, 4);
    const bk_hint_options options = {
        .mark = {.range = range},
        .is_after = source_take(from, 2) == 0,
        .stops = (bk_hint_stops)stops,
        .text = (const uint8_t *)word,
        .text_bytes = (uint32_t)strlen(word),
        .width = width,
    };
    bk_mark *added = &self->hints[self->hints_count];
    TEST_CHECK(bk_projection_hint_add(&self->projection, &options, added) == BK_OK);
    self->hints_count += 1;
}

static void zone_change(model *self, source *from) {
    const uint32_t action = source_take(from, 6);
    if (self->zones_count == MODEL_ZONES_MAX || (action < 2 && self->zones_count > 0)) {
        const uint32_t index = source_take(from, self->zones_count);
        bk_vertical_zone_remove(&self->projection, self->zones[index].mark);
        self->zones_count -= 1;
        self->zones[index] = self->zones[self->zones_count];
        return;
    }
    const uint32_t height = source_take(from, 90);
    if (action == 2 && self->zones_count > 0) {
        model_zone *zone = &self->zones[source_take(from, self->zones_count)];
        zone->options.height = zone->options.is_in_rows ? height * (BK_ROW_PARTS / 16U) : height;
        TEST_CHECK(
            bk_vertical_zone_change(&self->projection, zone->mark, zone->options.height) == BK_OK);
        return;
    }
    model_zone *zone = &self->zones[self->zones_count];
    *zone = (model_zone){.turn = self->turns,
        .options = {.place = letter_take(self, from),
            .height = height,
            .ordinal = (int32_t)source_take(from, 3) - 1,
            .is_in_rows = source_take(from, 3) == 0,
            .is_first = source_take(from, 6) == 0,
            .is_in_hidden = source_take(from, 3) == 0}};
    const bk_affinity affinity = affinity_take(from);
    zone->options.affinity = (uint8_t)affinity;
    if (zone->options.is_in_rows) zone->options.height = height * (BK_ROW_PARTS / 16U);
    TEST_CHECK(bk_vertical_zone_add(&self->projection, &zone->options, &zone->mark) == BK_OK);
    self->turns += 1;
    self->zones_count += 1;
}

static void tall_change(model *self, source *from) {
    if (self->tall_count == MODEL_TALL_MAX || (self->tall_count > 0 && source_take(from, 3) == 0)) {
        const uint32_t index = source_take(from, self->tall_count);
        bk_vertical_tall_remove(&self->projection, self->tall[index].mark);
        self->tall_count -= 1;
        self->tall[index] = self->tall[self->tall_count];
        return;
    }
    model_tall *tall = &self->tall[self->tall_count];
    tall->parts = (1U + source_take(from, 60)) * (BK_ROW_PARTS / 16U);
    const uint32_t one = letter_take(self, from);
    const uint32_t other = source_take(from, 3) == 0 ? one : letter_take(self, from);
    const bk_mark_range range = {
        .start = one < other ? one : other, .end = one < other ? other : one};
    TEST_CHECK(bk_vertical_tall_add(&self->projection, range, tall->parts, &tall->mark) == BK_OK);
    self->tall_count += 1;
}

static void rules_change(model *self, source *from) {
    if (source_take(from, 4) == 0) {
        // Other fonts, or none.
        self->fonts = source_take(from, 200);
        bk_widths_clear(&self->widths);
        self->rules.letter_widths = self->fonts < 40 ? NULL : &self->widths;
        bk_projection_rules_set(&self->projection, &self->rules);
        return;
    }
    if (source_take(from, 2) == 0) {
        self->row_height = 18U + source_take(from, 6);
        bk_vertical_row_height_set(&self->projection, self->row_height);
        return;
    }
    self->rules.row_width = (uint64_t)source_take(from, 30) * NARROW;
    const uint32_t indent = source_take(from, BK_WRAPPING_INDENT_DEEP + 1U);
    self->rules.indent = (bk_wrapping_indent)indent;
    self->rules.is_keeping_words = source_take(from, 2) == 0;
    bk_projection_rules_set(&self->projection, &self->rules);
}

static void action_run(model *self, source *from) {
    const uint32_t action = source_take(from, 15);
    const char *name = "action: other text";
    const bool is_free = self->has_commands && !self->has_heights && action >= 9 && action < 14;
    if (is_free || (self->has_commands && (action == 2 || action == 3))) {
        name = "action: a command over many lines";
        lines_change(self, from);
    } else if (self->has_commands && action == 4) {
        name = "action: undo or redo";
        text_undo(self, from);
    } else if (action < 5) {
        text_change(self, from);
    } else if (action == 5) {
        name = "action: lines hidden";
        lines_hide(self, from, true);
    } else if (action == 6) {
        name = "action: lines seen again";
        lines_hide(self, from, false);
    } else if (action < 9) {
        name = "action: a hint";
        hint_change(self, from);
    } else if (action < 12) {
        name = "action: a zone";
        zone_change(self, from);
    } else if (action < 14) {
        name = "action: tall rows";
        tall_change(self, from);
    } else {
        name = "action: another width, indent, font or height";
        rules_change(self, from);
    }
    model_counts_add(self->counts, name, 1);
}

void projection_model_run(const uint8_t *actions, uint32_t action_bytes, model_counts *counts) {
    static model self;
    self = (model){.lines = 1,
        .counts = counts,
        .rules = {
            .widths = {.narrow = NARROW, .wide = 2U * NARROW, .control = NARROW, .tab_size = 4}}};
    source from = {.bytes = actions, .count = action_bytes};
    TEST_CHECK(bk_wrapping_letters_set(&self.rules.letters, (const uint8_t *)"([{", 3,
                   (const uint8_t *)" \t})];,", 7) == BK_OK);
    self.has_commands = action_bytes > 0 && actions[0] != 0;
    self.has_heights = action_bytes > 0 && actions[0] % 4U == 0;
    static const char text_many[] = "a\n  b b b b b b b b b b b\n\n\t\tc c c\nd d\n"
                                    "e e e e e e e e e e e e e e e e e e\n\n\n  f\ng\n h h\ni\n";
    static char text[(MODEL_TEXTS * sizeof(text_many)) + 1U];
    text[0] = 0;
    for (uint32_t at = 0; self.has_commands && at < MODEL_TEXTS; at += 1) {
        test_text_add(text, sizeof(text), text_many);
    }
    self.document = app_document(&self.memory, text, 65536);
    const bk_reader opened = bk_document_reader(self.document);
    self.lines = bk_line_count(&opened);
    self.bytes = bk_reader_end(&opened).of[BK_SUM_BYTES];
    bk_arena arena = bk_arena_open(memory_of_projection, sizeof(memory_of_projection));
    // Without long lines, with all of their rows right at once, and going on in steps.
    const uint32_t kind = source_take(&from, 6);
    if (kind > 1) {
        self.long_limits = (bk_long_limits){.parts_max = kind % 2U == 0 ? 8 : 64,
            .part_bytes = 16,
            .line_bytes = 24,
            .exact_bytes = kind < 4 ? MODEL_TEXT_MAX * 2U : 64,
            .step_rows = 3};
    }
    const bk_projection_limits limits = {.spans_max = 700,
        .zones_max = MODEL_ZONES_MAX,
        .tall_max = MODEL_TALL_MAX,
        .hints_max = MODEL_HINTS_MAX,
        .hint_text_max = 1024,
        .long_lines = self.long_limits};
    self.projection = bk_projection_create(&arena, &limits);
    TEST_CHECK(bk_projection_attach(&self.projection, self.document, &self.rules) == BK_OK);
    bk_arena arena_widths = bk_arena_open(memory_of_widths, sizeof(memory_of_widths));
    self.widths = bk_widths_create(&arena_widths, MODEL_LETTERS_MAX);
    self.row_height = 20;
    bk_vertical_row_height_set(&self.projection, self.row_height);
    while (from.at < action_bytes) {
        model_counts_step(counts);
        action_run(&self, &from);
        model_check(&self, &from);
    }
    bk_projection_detach(&self.projection);
    TEST_CHECK(bk_document_destroy(self.document) == BK_OK);
}

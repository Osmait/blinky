#include "view/vertical.h"

#include "base/assert.h"
#include "base/divide.h"
#include "base/result.h"
#include "base/tree_nodes.h"
#include "base/units.h"
#include "edit/rows.h"
#include "text/blocks.h"
#include "text/document.h"
#include "text/marks.h"
#include "text/positions.h"
#include "text/reader.h"
#include "view/heights.h"
#include "view/projection.h"
#include "view/spans.h"

#include <stdbool.h>
#include <stddef.h>
#include <stdint.h>

// What the zones may add up to always fits, so the tall rows stop before the rest.
#define TALL_SUM_MAX (UINT32_MAX - (BK_ZONES_MAX * BK_HEIGHT_MAX))
// Each time that a guess is measured, what is at a height may be another line.
#define AT_TRIES 8U

// What a line has --------------------------------------------------------------------------------

typedef struct line_ends {
    uint32_t start;
    uint32_t end;
} line_ends;

static line_ends ends_of(const bk_reader *reader, uint32_t line) {
    const bk_line own = {line};
    const line_ends ends = {.start = bk_line_start(reader, own).of[BK_SUM_BYTES],
        .end = bk_line_end(reader, own).of[BK_SUM_BYTES]};
    BK_ASSERT(ends.start <= ends.end);
    BK_ASSERT(line < bk_line_count(reader));
    return ends;
}

static uint32_t line_of(const bk_projection *projection, uint32_t byte) {
    BK_ASSERT(projection->document != NULL);
    const bk_reader reader = bk_document_reader(projection->document);
    BK_ASSERT(byte <= bk_reader_end(&reader).of[BK_SUM_BYTES]);
    return bk_reader_place(&reader, (bk_byte){byte}).of[BK_SUM_BREAKS];
}

// A zone at the end of a line is seen if the next line is. So one under a line whose block is
// folded is not, and one after the last line of the block is.
static bool zone_is_seen(
    const bk_projection *projection, uint32_t index, uint32_t line, bool is_line_end) {
    BK_ASSERT(index < projection->heights.zones.count_max);
    if (projection->heights.entries[index].is_in_hidden) return true;
    const uint32_t lines = bk_spans_lines(&projection->spans);
    BK_ASSERT(line < lines);
    const uint32_t after = is_line_end && line + 1U < lines ? line + 1U : line;
    return bk_projection_is_seen(projection, (bk_line){after});
}

static void line_zones_load(bk_projection *projection, uint32_t line, line_ends ends) {
    bk_heights *heights = &projection->heights;
    BK_ASSERT(heights->zones_count == 0);
    BK_ASSERT(ends.start <= ends.end);
    if (heights->zones.count == 0) return;
    const bool has_rows = bk_projection_is_seen(projection, (bk_line){line});
    bk_marks_walk walk = bk_marks_search(
        &heights->zones, (bk_mark_range){.start = ends.start, .end = ends.end});
    bk_mark_found found;
    while (bk_marks_next(&heights->zones, &walk, &found)) {
        const uint32_t index = found.mark.index;
        const bk_zone_entry *entry = &heights->entries[index];
        if (entry->is_first) continue;
        const uint32_t place = found.range.start;
        bk_line_zone zone = {.index = index};
        if (has_rows) {
            zone.row = bk_projection_line_row(
                projection, (bk_line){line}, (bk_byte){place}, (bk_affinity)entry->affinity);
        }
        if (zone_is_seen(projection, index, line, place == ends.end)) {
            zone.height = bk_heights_of_zone(heights, index, projection->row_height);
        }
        bk_heights_line_zone(heights, &zone);
    }
}

static void line_tall_load(bk_projection *projection, uint32_t line, line_ends ends) {
    bk_heights *heights = &projection->heights;
    BK_ASSERT(heights->tall_count == 0);
    BK_ASSERT(ends.start <= ends.end);
    if (heights->tall.count == 0) return;
    const bk_line own = {line};
    uint32_t row_last = 0;
    bk_marks_walk walk = bk_marks_search(
        &heights->tall, (bk_mark_range){.start = ends.start, .end = ends.end});
    bk_mark_found found;
    while (bk_marks_next(&heights->tall, &walk, &found)) {
        if (row_last == 0) {
            // How many rows are tall is kept, so none of them may be a guess.
            bk_projection_line_finish(projection, own);
            row_last = bk_projection_line_rows(projection, own) - 1U;
        }
        const bk_mark_range range = found.range;
        const bool is_empty = range.start == range.end;
        const uint32_t height = bk_heights_of_parts(found.value, projection->row_height);
        bk_tall_rows rows = {.last = row_last, .height = height > 0 ? height : 1U};
        if (range.start > ends.start) {
            rows.first = bk_projection_line_row(projection, own, (bk_byte){range.start},
                is_empty ? BK_AFFINITY_LEFT : BK_AFFINITY_RIGHT);
        }
        if (range.end < ends.end) {
            rows.last = bk_projection_line_row(
                projection, own, (bk_byte){range.end}, BK_AFFINITY_LEFT);
        }
        bk_heights_line_tall(heights, &rows);
    }
}

static bk_heights_loaded loaded_now(const bk_projection *projection, uint32_t line, bool has_tall) {
    BK_ASSERT(projection->document != NULL);
    BK_ASSERT(projection->row_height > 0);
    return (bk_heights_loaded){.is_valid = true,
        .has_tall = has_tall,
        .line = line,
        .row_height = projection->row_height,
        .document = projection->document->version,
        .rules = projection->version,
        .hides = projection->hides,
        .seen = bk_projection_seen_version(projection)};
}

static bool loaded_is(const bk_heights_loaded *left, const bk_heights_loaded *right) {
    BK_ASSERT(right->is_valid);
    BK_ASSERT(right->row_height > 0);
    return left->is_valid && left->has_tall == right->has_tall && left->line == right->line &&
           left->row_height == right->row_height && left->document == right->document &&
           left->rules == right->rules && left->hides == right->hides && left->seen == right->seen;
}

// Leaves in `heights` what a line has. The rows of a long one ask for it one after another, and it
// is still there.
static void line_marks_load(bk_projection *projection, uint32_t line, bool has_tall) {
    BK_ASSERT(projection->document != NULL);
    BK_ASSERT(line < bk_spans_lines(&projection->spans));
    const bk_heights_loaded before = loaded_now(projection, line, has_tall);
    if (loaded_is(&projection->heights.loaded, &before)) return;
    const bk_reader reader = bk_document_reader(projection->document);
    const line_ends ends = ends_of(&reader, line);
    bk_heights_line_start(&projection->heights);
    line_zones_load(projection, line, ends);
    if (has_tall) line_tall_load(projection, line, ends);
    bk_heights_line_end(&projection->heights);
    // Looking for a row may count others, and then the ones that were found before may have moved.
    const bk_heights_loaded after = loaded_now(projection, line, has_tall);
    if (loaded_is(&before, &after)) projection->heights.loaded = after;
}

// The zones before the first row, as if they were of a line. An edit may move their marks, so they
// are looked for in all of them, from the start, where they almost always are.
static void first_zones_load(bk_projection *projection) {
    bk_heights *heights = &projection->heights;
    bk_heights_line_start(heights);
    bk_marks_walk walk = bk_marks_search(&heights->zones, (bk_mark_range){.end = UINT32_MAX});
    bk_mark_found found;
    while (heights->zones_count < heights->first_count &&
           bk_marks_next(&heights->zones, &walk, &found)) {
        const uint32_t index = found.mark.index;
        if (!heights->entries[index].is_first) continue;
        const bk_line_zone zone = {
            .index = index, .height = bk_heights_of_zone(heights, index, projection->row_height)};
        bk_heights_line_zone(heights, &zone);
    }
    bk_heights_line_end(heights);
    BK_ASSERT(heights->tall_count == 0);
    BK_ASSERT(heights->zones_count <= heights->zones.count);
}

static uint32_t zones_height(const bk_heights *heights) {
    BK_ASSERT(heights->zones_count <= BK_ZONES_MAX);
    uint32_t height = 0;
    for (uint32_t at = 0; at < heights->zones_count; at += 1) {
        BK_ASSERT(heights->line_zones[at].height <= BK_HEIGHT_MAX);
        height += heights->line_zones[at].height;
    }
    return height;
}

// Keeping it in the spans ------------------------------------------------------------------------

static bool extra_is_some(bk_span_extra extra) {
    BK_ASSERT(extra.rows == 0 || extra.height > 0);
    return extra.height > 0;
}

static void line_refresh(bk_projection *projection, uint32_t line, bool is_measuring) {
    bk_spans *spans = &projection->spans;
    const bk_span before = bk_spans_at_line(spans, line);
    BK_ASSERT(before.line <= line);
    const bool has_rows = before.kind != BK_SPAN_HIDDEN;
    const bool has_extra = extra_is_some(before.extra);
    line_marks_load(projection, line, has_rows);
    const bk_heights *heights = &projection->heights;
    bk_span_extra extra = {.height = zones_height(heights)};
    // Without room, the rows are as the others.
    const bk_tall_sum tall = bk_heights_line_before(heights, UINT32_MAX);
    const uint64_t sum = bk_spans_total(spans).extra.height - before.extra.height +
                         (uint64_t)extra.height;
    const bool has_room = has_extra || bk_projection_has_room(projection);
    if (tall.rows > 0 && has_room && sum + tall.height <= TALL_SUM_MAX) {
        extra.rows = tall.rows;
        extra.height += (uint32_t)tall.height;
    }
    BK_ASSERT(extra.height >= extra.rows);
    // It leaves the span where it was, and what was known of others there is a guess now. So the
    // rows after it may move.
    if (has_rows && (is_measuring || extra.rows > 0)) {
        const uint32_t rows = bk_projection_line_rows(projection, (bk_line){line});
        bk_projection_unmeasure(projection, (bk_line){line});
        projection->measures += 1;
        bk_spans_line_set(spans, line, rows, extra);
    } else if (has_extra || extra_is_some(extra)) {
        bk_projection_unmeasure(projection, (bk_line){line});
        projection->measures += 1;
        bk_spans_extra_set(spans, line, extra);
    }
}

void bk_vertical_line_measure(bk_projection *projection, bk_line line) {
    BK_ASSERT(projection->document != NULL);
    BK_ASSERT(bk_projection_is_seen(projection, line));
    line_refresh(projection, line.at, true);
}

static void zones_refresh(bk_projection *projection, uint32_t first, uint32_t last) {
    const bk_marks *zones = &projection->heights.zones;
    BK_ASSERT(first <= last);
    BK_ASSERT(zones->count > 0);
    const bk_reader reader = bk_document_reader(projection->document);
    const bk_mark_range range = {
        .start = ends_of(&reader, first).start, .end = ends_of(&reader, last).end};
    bk_marks_walk walk = bk_marks_search(zones, range);
    bk_mark_found found;
    uint32_t next = first;
    while (bk_marks_next(zones, &walk, &found)) {
        const uint32_t line = line_of(projection, found.range.start);
        // They come in order, so the ones of a line are together.
        if (line < next || projection->heights.entries[found.mark.index].is_first) continue;
        line_refresh(projection, line, false);
        next = line + 1U;
    }
}

static void tall_refresh(bk_projection *projection, uint32_t first, uint32_t last) {
    const bk_marks *tall = &projection->heights.tall;
    BK_ASSERT(first <= last);
    BK_ASSERT(tall->count > 0);
    const bk_reader reader = bk_document_reader(projection->document);
    const bk_mark_range range = {
        .start = ends_of(&reader, first).start, .end = ends_of(&reader, last).end};
    bk_marks_walk walk = bk_marks_search(tall, range);
    bk_mark_found found;
    uint32_t next = first;
    while (bk_marks_next(tall, &walk, &found)) {
        const uint32_t line_first = line_of(projection, found.range.start);
        const uint32_t line_last = line_of(projection, found.range.end);
        if (line_first > next) next = line_first;
        while (next <= line_last && next <= last) {
            const bk_span span = bk_spans_at_line(&projection->spans, next);
            if (span.kind == BK_SPAN_HIDDEN) {
                next = span.line + span.lines;
                continue;
            }
            const bool is_done = span.extra.rows > 0;
            if (!is_done && !bk_projection_has_room(projection)) return;
            if (!is_done) line_refresh(projection, next, false);
            next += 1;
        }
    }
}

void bk_vertical_refresh(bk_projection *projection, bk_line line, uint32_t lines) {
    BK_ASSERT(lines > 0);
    BK_ASSERT(lines <= bk_spans_lines(&projection->spans) - line.at);
    bk_heights *heights = &projection->heights;
    heights->loaded.is_valid = false; // A zone or a height is another one now.
    const uint32_t end = line.at + lines;
    // First, what is there and may not be any more.
    uint32_t next = line.at;
    const bool has_extra = extra_is_some(bk_spans_total(&projection->spans).extra);
    while (has_extra && next < end) {
        const bk_span span = bk_spans_at_line(&projection->spans, next);
        if (extra_is_some(span.extra)) line_refresh(projection, next, false);
        next = span.line + span.lines;
    }
    if (heights->zones.count > 0) zones_refresh(projection, line.at, end - 1U);
    if (heights->tall.count > 0) tall_refresh(projection, line.at, end - 1U);
}

// What the app adds ------------------------------------------------------------------------------

static void first_refresh(bk_projection *projection) {
    BK_ASSERT(projection->document != NULL);
    BK_ASSERT(projection->row_height > 0);
    first_zones_load(projection);
    projection->heights.first_height = zones_height(&projection->heights);
}

void bk_vertical_row_height_set(bk_projection *projection, uint32_t row_height) {
    BK_ASSERT(row_height > 0);
    BK_ASSERT(row_height <= BK_HEIGHT_MAX);
    if (projection->row_height == row_height) return;
    projection->row_height = row_height;
    first_refresh(projection);
    bk_vertical_refresh(projection, (bk_line){0}, bk_spans_lines(&projection->spans));
}

// How high a zone is where it is now: nothing if it is not seen.
static uint32_t zone_height_now(const bk_projection *projection, bk_mark zone) {
    const bk_heights *heights = &projection->heights;
    BK_ASSERT(bk_marks_is_used(&heights->zones, zone));
    const uint32_t height = bk_heights_of_zone(heights, zone.index, projection->row_height);
    if (heights->entries[zone.index].is_first) return height;
    const uint32_t place = bk_marks_range(&heights->zones, zone).start;
    const uint32_t line = line_of(projection, place);
    const bk_reader reader = bk_document_reader(projection->document);
    const bool is_line_end = place == ends_of(&reader, line).end;
    BK_ASSERT(height <= BK_HEIGHT_MAX);
    return zone_is_seen(projection, zone.index, line, is_line_end) ? height : 0;
}

static bool line_has_tall(const bk_projection *projection, uint32_t line) {
    const bk_marks *tall = &projection->heights.tall;
    BK_ASSERT(line < bk_spans_lines(&projection->spans));
    if (tall->count == 0) return false;
    const bk_reader reader = bk_document_reader(projection->document);
    const line_ends ends = ends_of(&reader, line);
    BK_ASSERT(ends.start <= ends.end);
    bk_marks_walk walk = bk_marks_search(
        tall, (bk_mark_range){.start = ends.start, .end = ends.end});
    bk_mark_found found;
    return bk_marks_next(tall, &walk, &found);
}

// A zone went from one height to another one. The others of its line are as they were, so only the
// difference counts: many changes in one line do not look at all of its zones each time.
static void zone_follow(
    bk_projection *projection, uint32_t place, bool is_first, uint32_t before, uint32_t after) {
    bk_heights *heights = &projection->heights;
    BK_ASSERT(projection->document != NULL);
    BK_ASSERT(!is_first || heights->zones.count >= heights->first_count);
    heights->loaded.is_valid = false;
    if (is_first) {
        BK_ASSERT(heights->first_height >= before);
        heights->first_height = heights->first_height - before + after;
        return;
    }
    const uint32_t line = line_of(projection, place);
    if (line_has_tall(projection, line)) {
        // Whether its rows may be tall depends on what everything adds up to.
        bk_vertical_refresh(projection, (bk_line){line}, 1);
        return;
    }
    bk_span_extra extra = bk_spans_at_line(&projection->spans, line).extra;
    BK_ASSERT(extra.rows == 0);
    BK_ASSERT(extra.height >= before);
    if (before == after) return;
    extra.height = extra.height - before + after;
    // As in `line_refresh`: the rows after it may move.
    bk_projection_unmeasure(projection, (bk_line){line});
    projection->measures += 1;
    bk_spans_extra_set(&projection->spans, line, extra);
}

bk_result bk_vertical_zone_add(
    bk_projection *projection, const bk_zone_options *options, bk_mark *added) {
    BK_ASSERT(projection->document != NULL);
    BK_ASSERT(added != NULL);
    bk_zone_options own = *options;
    if (own.is_first) own.place = 0;
    const bk_reader reader = bk_document_reader(projection->document);
    if (!bk_reader_is_place(&reader, own.place)) return BK_INVALID;
    const bk_result result = bk_heights_zone_add(&projection->heights, &own, added);
    if (result != BK_OK) return result;
    zone_follow(projection, own.place, own.is_first, 0, zone_height_now(projection, *added));
    return result;
}

void bk_vertical_zone_remove(bk_projection *projection, bk_mark zone) {
    BK_ASSERT(projection->document != NULL);
    BK_ASSERT(bk_marks_is_used(&projection->heights.zones, zone));
    const uint32_t place = bk_marks_range(&projection->heights.zones, zone).start;
    const bool is_first = projection->heights.entries[zone.index].is_first;
    const uint32_t before = zone_height_now(projection, zone);
    bk_heights_zone_remove(&projection->heights, zone);
    zone_follow(projection, place, is_first, before, 0);
}

bk_result bk_vertical_zone_change(bk_projection *projection, bk_mark zone, uint32_t height) {
    BK_ASSERT(projection->document != NULL);
    BK_ASSERT(bk_marks_is_used(&projection->heights.zones, zone));
    bk_zone_entry *entry = &projection->heights.entries[zone.index];
    if (height > (entry->is_in_rows ? BK_ROW_PARTS_MAX : BK_HEIGHT_MAX)) return BK_INVALID;
    const uint32_t before = zone_height_now(projection, zone);
    entry->height = height;
    const uint32_t place = bk_marks_range(&projection->heights.zones, zone).start;
    zone_follow(projection, place, entry->is_first, before, zone_height_now(projection, zone));
    return BK_OK;
}

static void range_refresh(bk_projection *projection, bk_mark_range range) {
    BK_ASSERT(range.start <= range.end);
    const uint32_t first = line_of(projection, range.start);
    const uint32_t last = line_of(projection, range.end);
    BK_ASSERT(first <= last);
    bk_vertical_refresh(projection, (bk_line){first}, last - first + 1U);
}

bk_result bk_vertical_tall_add(
    bk_projection *projection, bk_mark_range range, uint32_t parts, bk_mark *added) {
    BK_ASSERT(projection->document != NULL);
    BK_ASSERT(range.start <= range.end);
    const bk_reader reader = bk_document_reader(projection->document);
    const bool is_start_place = bk_reader_is_place(&reader, range.start);
    if (!is_start_place || !bk_reader_is_place(&reader, range.end)) return BK_INVALID;
    const bk_result result = bk_heights_tall_add(&projection->heights, range, parts, added);
    if (result == BK_OK) range_refresh(projection, range);
    return result;
}

void bk_vertical_tall_remove(bk_projection *projection, bk_mark tall) {
    BK_ASSERT(projection->document != NULL);
    BK_ASSERT(bk_marks_is_used(&projection->heights.tall, tall));
    const bk_mark_range range = bk_marks_range(&projection->heights.tall, tall);
    bk_marks_remove(&projection->heights.tall, tall);
    range_refresh(projection, range);
}

// Where things are -------------------------------------------------------------------------------

uint64_t bk_vertical_height(const bk_projection *projection) {
    const bk_span total = bk_spans_total(&projection->spans);
    BK_ASSERT(total.rows > 0);
    BK_ASSERT(projection->row_height > 0);
    return projection->heights.first_height +
           bk_spans_height(total.rows, total.extra, projection->row_height);
}

static uint64_t span_top(const bk_projection *projection, const bk_span *span) {
    BK_ASSERT(span->lines > 0);
    BK_ASSERT(span->extra_before.rows <= span->row);
    return projection->heights.first_height +
           bk_spans_height(span->row, span->extra_before, projection->row_height);
}

// Of the rows of the line in `heights` before one, without its zones.
static uint64_t rows_height(const bk_projection *projection, uint32_t row) {
    const bk_tall_sum tall = bk_heights_line_before(&projection->heights, row);
    BK_ASSERT(tall.rows <= row);
    BK_ASSERT(projection->row_height > 0);
    return ((uint64_t)(row - tall.rows) * projection->row_height) + tall.height;
}

// Of the zones of the line in `heights` that go before one of its rows.
static uint32_t zones_before(const bk_heights *heights, uint32_t row) {
    uint32_t height = 0;
    BK_ASSERT(heights->zones_count <= heights->zones.count);
    for (uint32_t at = 0; at < heights->zones_count; at += 1) {
        const bk_line_zone *zone = &heights->line_zones[at];
        BK_ASSERT(zone->height <= BK_HEIGHT_MAX);
        if (zone->row >= row) break;
        height += zone->height;
    }
    return height;
}

// The box of a row of the line in `heights`, whose top is known.
static bk_box row_box(const bk_projection *projection, uint64_t top, uint32_t row) {
    BK_ASSERT(row < UINT32_MAX);
    const uint64_t before = rows_height(projection, row);
    const uint64_t height = rows_height(projection, row + 1U) - before;
    BK_ASSERT(height > 0);
    BK_ASSERT(height <= BK_HEIGHT_MAX);
    return (bk_box){
        .top = top + before + zones_before(&projection->heights, row), .height = (uint32_t)height};
}

// Lines that were measured and have nothing else: where their rows are is known without reading
// them. A line alone may be a long one, whose rows are counted when somebody looks at them.
static bool span_is_plain(const bk_span *span) {
    BK_ASSERT(span->lines > 0);
    BK_ASSERT(span->kind != BK_SPAN_EVEN || span->rows >= span->lines);
    if (extra_is_some(span->extra) || !bk_span_is_known(span)) return false;
    return span->kind == BK_SPAN_EVEN || span->lines > 1;
}

static bk_vertical_spot spot_plain(
    const bk_projection *projection, const bk_span *span, uint32_t row) {
    BK_ASSERT(row >= span->row);
    BK_ASSERT(row - span->row < span->rows);
    const uint64_t before = (uint64_t)(row - span->row) * projection->row_height;
    const bk_box box = {
        .top = span_top(projection, span) + before, .height = projection->row_height};
    return (bk_vertical_spot){.row = row, .zone = BK_NO_ZONE, .box = box};
}

// A row and its box. If its line was a guess, it may be a row close to it.
static bk_vertical_spot spot_row(bk_projection *projection, uint32_t row) {
    BK_ASSERT(row < bk_projection_rows(projection));
    const bk_view_row own = bk_projection_row(projection, row);
    const bk_span span = bk_spans_at_line(&projection->spans, own.line);
    BK_ASSERT(own.row >= span.row);
    const uint64_t top = span_top(projection, &span);
    if (!extra_is_some(span.extra)) {
        const uint64_t before = (uint64_t)(own.row - span.row) * projection->row_height;
        const bk_box box = {.top = top + before, .height = projection->row_height};
        return (bk_vertical_spot){.row = own.row, .zone = BK_NO_ZONE, .box = box};
    }
    line_marks_load(projection, own.line, span.extra.rows > 0);
    return (bk_vertical_spot){
        .row = own.row, .zone = BK_NO_ZONE, .box = row_box(projection, top, own.row_in_line)};
}

bk_box bk_vertical_row(bk_projection *projection, uint32_t row) {
    BK_ASSERT(projection->document != NULL);
    BK_ASSERT(row < bk_projection_rows(projection));
    bk_span span = {.lines = 0};
    return bk_vertical_row_near(projection, row, &span);
}

bk_box bk_vertical_row_near(bk_projection *projection, uint32_t row, bk_span *span) {
    BK_ASSERT(projection->document != NULL);
    BK_ASSERT(row < bk_projection_rows(projection));
    const bool is_near = row >= span->row && row - span->row < span->rows;
    if (!is_near) *span = bk_spans_at_row(&projection->spans, row);
    if (span_is_plain(span)) return spot_plain(projection, span, row).box;
    if (!extra_is_some(span->extra) && bk_span_is_known(span)) {
        // It stays if looking at the row counts nothing.
        const uint64_t version = bk_projection_seen_version(projection);
        (void)bk_projection_row(projection, row);
        if (bk_projection_seen_version(projection) == version) {
            return spot_plain(projection, span, row).box;
        }
    }
    // Reading it may change its span.
    span->rows = 0;
    // Looking for the zones of its line may count more of it. Each turn but the last one does.
    bk_box box = {.height = 0};
    bk_settling settling = {.turns = 0};
    while (bk_projection_is_moving(projection, &settling)) {
        const uint32_t rows = bk_projection_rows(projection);
        box = spot_row(projection, row < rows ? row : rows - 1U).box;
    }
    BK_ASSERT(box.height > 0);
    return box;
}

bk_view_place bk_vertical_place(
    bk_projection *projection, const bk_vertical_asked *asked, bk_box *box) {
    BK_ASSERT(projection->document != NULL);
    BK_ASSERT(asked->aside == 0 || asked->affinity == BK_AFFINITY_NONE);
    bk_view_place found = {.row = 0};
    // Looking for the zones of its line may count more of it, and then its row is another one.
    bk_settling settling = {.turns = 0};
    while (bk_projection_is_moving(projection, &settling)) {
        found = asked->aside != 0
                    ? bk_projection_place_aside(projection, asked->place, asked->aside)
                    : bk_projection_place_of(projection, asked->place, asked->affinity);
        *box = bk_vertical_row(projection, found.row);
    }
    return found;
}

// How many whole rows of the line in `heights` are in a height, from none to `rows`, by halves.
static uint32_t rows_in(const bk_projection *projection, uint64_t height, uint32_t rows) {
    BK_ASSERT(rows > 0);
    uint32_t low = 0;
    uint32_t high = rows;
    while (low < high) {
        const uint32_t middle = high - ((high - low) / 2U);
        if (rows_height(projection, middle) <= height) {
            low = middle;
        } else {
            high = middle - 1U;
        }
    }
    BK_ASSERT(low <= rows);
    return low;
}

// The same with rows that are as the others. It leaves what `heights` has.
static uint32_t rows_even_in(const bk_projection *projection, uint64_t height, uint32_t rows) {
    BK_ASSERT(rows > 0);
    BK_ASSERT(projection->row_height > 0);
    const uint64_t whole = bk_divide(height, projection->row_height).whole;
    return whole < rows ? (uint32_t)whole : rows;
}

// The first zone of the ones in `heights` that ends after a height, if there are no rows.
static uint32_t zone_in(const bk_heights *heights, uint64_t height, uint64_t *top) {
    BK_ASSERT(heights->zones_count > 0);
    uint64_t before = 0;
    uint32_t at = 0;
    while (before + heights->line_zones[at].height <= height) {
        before += heights->line_zones[at].height;
        at += 1;
        BK_ASSERT(at < heights->zones_count);
    }
    *top = before;
    return at;
}

static bk_vertical_spot spot_last(bk_projection *projection) {
    const uint32_t rows = bk_projection_rows(projection);
    BK_ASSERT(rows > 0);
    const bk_vertical_spot spot = spot_row(projection, rows - 1U);
    BK_ASSERT(spot.box.height > 0);
    return spot;
}

static bk_vertical_spot spot_zone(
    const bk_projection *projection, uint32_t zone, uint64_t top, uint32_t row) {
    const uint32_t rows = bk_projection_rows(projection);
    BK_ASSERT(zone < projection->heights.zones_count);
    const bk_line_zone *own = &projection->heights.line_zones[zone];
    BK_ASSERT(own->height > 0);
    return (bk_vertical_spot){.row = row < rows ? row : rows - 1U,
        .zone = own->index,
        .box = {.top = top, .height = own->height}};
}

// Inside of a line with zones or tall rows. `inside` is from its top.
static bk_vertical_spot spot_in_line(
    bk_projection *projection, const bk_span *span, uint64_t inside) {
    const bk_heights *heights = &projection->heights;
    BK_ASSERT(span->lines == 1);
    BK_ASSERT(inside < span->extra.height + ((uint64_t)span->rows * projection->row_height));
    const uint64_t top = span_top(projection, span);
    line_marks_load(projection, span->line, span->extra.rows > 0);
    uint64_t zones = 0; // The height of the ones before.
    for (uint32_t at = 0; at < heights->zones_count; at += 1) {
        const bk_line_zone *zone = &heights->line_zones[at];
        const uint32_t row_end = span->rows > 0 ? zone->row + 1U : 0;
        const uint64_t before = rows_height(projection, row_end) + zones;
        if (inside < before) break;
        if (inside < before + zone->height) {
            return spot_zone(projection, at, top + before, span->row + row_end);
        }
        zones += zone->height;
    }
    const uint32_t row = rows_in(projection, inside - zones, span->rows);
    const uint32_t found = span->row + (row < span->rows ? row : span->rows - 1U);
    // Looking for the zones may count more of a long line, and then it may have less rows than its
    // span. Whoever asks goes again, as something was measured.
    const uint32_t rows = bk_projection_rows(projection);
    return spot_row(projection, found < rows ? found : rows - 1U);
}

// The span at a height, after measuring what may be there.
static bk_span span_measured_at(bk_projection *projection, uint64_t height) {
    const uint32_t row_height = projection->row_height;
    BK_ASSERT(height >= projection->heights.first_height);
    const uint64_t inside = height - projection->heights.first_height;
    bk_span span = bk_spans_at_height(&projection->spans, inside, row_height);
    if (span_is_plain(&span)) return span;
    for (uint32_t turn = 0; turn < AT_TRIES && span.kind != BK_SPAN_HIDDEN; turn += 1) {
        const uint64_t own = height - span_top(projection, &span);
        const uint32_t rows = rows_even_in(projection, own, span.rows);
        const uint32_t row = span.row + (rows < span.rows ? rows : span.rows - 1U);
        (void)bk_projection_row(projection, row);
        const uint32_t line = span.line;
        const uint32_t lines = span.lines;
        const bk_spans *spans = &projection->spans;
        const bk_span total = bk_spans_total(spans);
        if (inside >= bk_spans_height(total.rows, total.extra, row_height)) break;
        span = bk_spans_at_height(spans, inside, row_height);
        if (span.kind != BK_SPAN_GUESS && span.line == line && span.lines == lines) break;
    }
    BK_ASSERT(span.lines > 0);
    return span;
}

static bk_vertical_spot spot_at(bk_projection *projection, uint64_t height, bk_span *plain) {
    BK_ASSERT(projection->row_height > 0);
    if (height < projection->heights.first_height) {
        first_zones_load(projection);
        uint64_t top = 0;
        const uint32_t zone = zone_in(&projection->heights, height, &top);
        return spot_zone(projection, zone, top, 0);
    }
    if (height >= bk_vertical_height(projection)) return spot_last(projection);
    const bk_span span = span_measured_at(projection, height);
    // What was measured may have made everything shorter.
    if (height >= bk_vertical_height(projection)) return spot_last(projection);
    const uint64_t inside = height - span_top(projection, &span);
    if (extra_is_some(span.extra)) return spot_in_line(projection, &span, inside);
    BK_ASSERT(span.rows > 0);
    const uint32_t inside_row = rows_even_in(projection, inside, span.rows);
    const uint32_t row = span.row + (inside_row < span.rows ? inside_row : span.rows - 1U);
    if (!span_is_plain(&span)) return spot_row(projection, row);
    *plain = span;
    return spot_plain(projection, &span, row);
}

bk_vertical_spot bk_vertical_at_near(bk_projection *projection, uint64_t height, bk_span *span) {
    BK_ASSERT(projection->document != NULL);
    BK_ASSERT(projection->row_height > 0);
    if (span->rows > 0) {
        const uint64_t top = span_top(projection, span);
        const uint64_t inside = height - top;
        if (height >= top && inside < (uint64_t)span->rows * projection->row_height) {
            const uint32_t row = (uint32_t)bk_divide(inside, projection->row_height).whole;
            return spot_plain(projection, span, span->row + row);
        }
    }
    // What is measured may move what is there. Each turn but the last one measures something.
    bk_vertical_spot spot = {.zone = BK_NO_ZONE};
    bk_settling settling = {.turns = 0};
    while (bk_projection_is_moving(projection, &settling)) {
        span->rows = 0;
        spot = spot_at(projection, height, span);
    }
    BK_ASSERT(spot.box.height > 0);
    return spot;
}

bk_vertical_spot bk_vertical_at(bk_projection *projection, uint64_t height) {
    BK_ASSERT(projection->document != NULL);
    bk_span span = {.lines = 0};
    const bk_vertical_spot spot = bk_vertical_at_near(projection, height, &span);
    BK_ASSERT(spot.box.height > 0);
    return spot;
}

// Without measuring ------------------------------------------------------------------------------

// The rows of the first lines of a span, as if all of them had the same.
static uint32_t rows_of(const bk_span *span, uint32_t lines) {
    BK_ASSERT(span->lines > 0);
    BK_ASSERT(lines <= span->lines);
    if (span->rows == span->lines) return lines;
    return (uint32_t)bk_divide((uint64_t)span->rows * lines, span->lines).whole;
}

bool bk_vertical_line_box(const bk_projection *projection, bk_line line, bk_box *box) {
    const bk_span span = bk_spans_at_line(&projection->spans, line.at);
    BK_ASSERT(span.kind != BK_SPAN_HIDDEN);
    BK_ASSERT(box != NULL);
    const bool has_one_row = span.kind == BK_SPAN_EVEN && span.rows == span.lines;
    const bool is_exact = has_one_row && !extra_is_some(span.extra);
    if (bk_span_is_known(&span) && !is_exact) return false;
    const uint32_t before = line.at - span.line;
    const uint32_t first = rows_of(&span, before);
    const uint32_t rows = rows_of(&span, before + 1U) - first;
    box->top = span_top(projection, &span) + ((uint64_t)first * projection->row_height);
    box->height = (rows > 0 ? rows : 1U) * projection->row_height;
    BK_ASSERT(box->height > 0);
    BK_ASSERT(box->top < bk_vertical_height(projection));
    return true;
}

bk_line bk_vertical_line_at(const bk_projection *projection, uint64_t height) {
    const uint64_t first_height = projection->heights.first_height;
    const uint64_t total = bk_vertical_height(projection);
    BK_ASSERT(total > first_height);
    uint64_t inside = height > first_height ? height - first_height : 0;
    if (height >= total) inside = total - first_height - 1U;
    const bk_span span = bk_spans_at_height(&projection->spans, inside, projection->row_height);
    if (span.kind == BK_SPAN_HIDDEN) {
        // A zone of a hidden line.
        const uint32_t after = bk_projection_line_seen(projection, span.line, false);
        if (after != UINT32_MAX) return (bk_line){after};
        return (bk_line){bk_projection_line_seen(projection, span.line, true)};
    }
    const uint64_t own = first_height + inside - span_top(projection, &span);
    uint32_t low = 0;
    uint32_t high = span.lines - 1U;
    while (low < high) {
        const uint32_t middle = high - ((high - low) / 2U);
        if ((uint64_t)rows_of(&span, middle) * projection->row_height <= own) {
            low = middle;
        } else {
            high = middle - 1U;
        }
    }
    BK_ASSERT(low < span.lines);
    return (bk_line){span.line + low};
}

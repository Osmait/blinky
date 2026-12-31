#include "view/projection.h"

#include "base/arena.h"
#include "base/assert.h"
#include "base/result.h"
#include "base/tree_nodes.h"
#include "base/units.h"
#include "edit/rows.h"
#include "text/blocks.h"
#include "text/change.h"
#include "text/document.h"
#include "text/followers.h"
#include "text/marks.h"
#include "text/positions.h"
#include "text/reader.h"
#include "view/escapes.h"
#include "view/heights.h"
#include "view/hints.h"
#include "view/line_rows.h"
#include "view/line_walk.h"
#include "view/long_lines.h"
#include "view/spans.h"
#include "view/vertical.h"
#include "view/widths.h"
#include "view/wrapping.h"

#include <stdalign.h>
#include <stdbool.h>
#include <stddef.h>
#include <stdint.h>

// One step of measuring reads up to so many bytes, and one line more.
#define STEP_BYTES 8192U

// With more lines between the first and the last one without some width, all of them are measured
// again.
#define ROUGH_LINES_MAX 4096U

// The lines that change in a command go together if there are no more of the others between them.
#define NEAR_LINES 4U

// The rows after what somebody looks for that are loaded with it: a screen, so that the ones that
// ask for its rows one by one do not load each part.
#define ROWS_AFTER 64U

// Measuring --------------------------------------------------------------------------------------

static void rough_add(bk_projection *projection, uint32_t line) {
    const uint32_t start = projection->rough_line;
    const uint32_t end = start + projection->rough_lines;
    BK_ASSERT(end >= start);
    BK_ASSERT(line < bk_spans_lines(&projection->spans));
    const bool is_first = projection->rough_lines == 0;
    const uint32_t start_new = is_first || line < start ? line : start;
    const uint32_t end_new = is_first || line >= end ? line + 1U : end;
    projection->rough_line = start_new;
    projection->rough_lines = end_new - start_new;
}

static bk_projection_counted *counted_of(const bk_projection *projection, uint32_t line) {
    BK_ASSERT(projection->counted != NULL);
    BK_ASSERT(line < UINT32_MAX);
    return &projection->counted[line % BK_PROJECTION_COUNTED];
}

// The rows of a line, or zero if nobody counted them since it changed.
static uint32_t counted_get(const bk_projection *projection, uint32_t line) {
    const bk_projection_counted *own = counted_of(projection, line);
    BK_ASSERT(projection->document != NULL);
    BK_ASSERT(own->rows == 0 || own->line < bk_spans_lines(&projection->spans));
    return own->line == line ? own->rows : 0;
}

// All of them, whatever there is in memory that nobody has used yet.
static void counted_clear(bk_projection *projection) {
    BK_ASSERT(projection->counted != NULL);
    BK_ASSERT(projection->document != NULL);
    for (uint32_t index = 0; index < BK_PROJECTION_COUNTED; index += 1) {
        projection->counted[index] = (bk_projection_counted){.line = 0};
    }
}

static void counted_forget(bk_projection *projection, uint32_t line, uint32_t lines) {
    BK_ASSERT(projection->counted != NULL);
    BK_ASSERT(lines > 0);
    for (uint32_t index = 0; index < BK_PROJECTION_COUNTED; index += 1) {
        bk_projection_counted *own = &projection->counted[index];
        if (own->line >= line && own->line - line < lines) own->rows = 0;
    }
}

// Reading a line. Most times it is the one after the last one that was read, or the same.
static bk_line_source line_read(bk_projection *projection, const bk_reader *reader, uint32_t line) {
    bk_projection_read *read = &projection->read;
    BK_ASSERT(projection->document != NULL);
    BK_ASSERT(!read->is_valid || read->bytes.end <= bk_reader_end(reader).of[BK_SUM_BYTES]);
    if (read->is_valid && read->line + 1U == line) {
        read->bytes = bk_reader_line_next(reader, (bk_line){line}, read->bytes);
    } else if (!read->is_valid || read->line != line) {
        read->bytes = bk_reader_line(reader, (bk_line){line});
    }
    read->is_valid = true;
    read->line = line;
    const bk_line_rules *rules = &projection->rules;
    // Without wrapping it changes nothing, and it reads all of the line.
    const bool has_escapes = rules->is_cutting_escaped && rules->row_width > 0 &&
                             bk_escapes_has(&projection->escapes, reader, line, read->bytes);
    bk_line_source source = bk_line_source_at(
        rules, reader, &projection->hints, read->bytes, has_escapes);
    projection->near = (bk_reader_near){.start = 0};
    source.near = &projection->near;
    return source;
}

// Whatever was read of a line, or found out about its rows, may not be so any more.
static void line_forget(bk_projection *projection) {
    BK_ASSERT(projection->document != NULL);
    BK_ASSERT(projection->cuts != NULL);
    projection->line.is_valid = false;
    projection->found.is_valid = false;
    projection->read.is_valid = false;
}

// From now on they are a guess.
static void rough_forget(bk_projection *projection) {
    if (projection->rough_lines == 0) return;
    BK_ASSERT(projection->document != NULL);
    line_forget(projection);
    bk_projection_unmeasure(projection, (bk_line){projection->rough_line});
    if (projection->rough_lines > ROUGH_LINES_MAX) {
        bk_spans_stale(&projection->spans);
        projection->measured = 0;
    } else {
        bk_spans_lines_stale(&projection->spans, projection->rough_line, projection->rough_lines);
    }
    for (uint32_t index = 0; index < BK_LONG_LINES; index += 1) {
        bk_long_line *own = &projection->long_lines.lines[index];
        if (own->used > 0) bk_long_line_rough_forget(own);
    }
    projection->rough_lines = 0;
}

// The rows of a line, if somebody measured it alone. Zero if nobody did.
static uint32_t long_rows_before(const bk_projection *projection, uint32_t line) {
    const bk_span span = bk_spans_at_line(&projection->spans, line);
    BK_ASSERT(span.lines > 0);
    BK_ASSERT(span.kind != BK_SPAN_HIDDEN);
    return span.kind == BK_SPAN_EVEN || span.lines == 1 ? span.rows / span.lines : 0;
}

// Another line takes the place of this one. If it was not right yet, somebody has to measure it
// from its start again.
static void long_leave(bk_projection *projection, bk_long_line *own) {
    BK_ASSERT(projection->document != NULL);
    if (own->used == 0) return;
    const uint32_t line = own->line;
    BK_ASSERT(line < bk_spans_lines(&projection->spans));
    const bool is_right = bk_long_line_is_exact(own);
    bk_long_line_clear(own);
    if (is_right || !bk_projection_is_seen(projection, (bk_line){line})) return;
    bk_projection_unmeasure(projection, (bk_line){line});
    bk_spans_lines_stale(&projection->spans, line, 1);
}

// The rows of a long line to walk at once. All of them, if it is not so long. The ones with a
// height of their own are counted, so they have to be right too.
static uint32_t long_rows_max(
    const bk_projection *projection, const bk_line_source *source, uint32_t line) {
    const bk_long_limits *limits = &projection->long_lines.limits;
    const uint32_t bytes = source->end - source->start + source->hint_bytes;
    BK_ASSERT(source->start <= source->end);
    BK_ASSERT(limits->step_rows > 0);
    if (bytes <= limits->exact_bytes) return UINT32_MAX;
    const bool is_tall = bk_spans_at_line(&projection->spans, line).extra.rows > 0;
    return is_tall ? UINT32_MAX : limits->step_rows;
}

// The parts of a line, or NULL if it is not long. What an edit changed is walked, or a part of it.
static bk_long_line *long_touch(
    bk_projection *projection, const bk_line_source *source, uint32_t line) {
    bk_long_lines *lines = &projection->long_lines;
    BK_ASSERT(source->start <= source->end);
    BK_ASSERT(projection->rules.row_width > 0);
    if (!bk_long_lines_has(lines, source)) return NULL;
    bk_long_line *own = bk_long_lines_find(lines, line);
    const bool is_there = own != NULL;
    if (own != NULL && !bk_long_line_is_of(own, source)) {
        bk_long_line_clear(own);
        own = NULL;
    }
    if (own == NULL) {
        own = bk_long_lines_oldest(lines);
        long_leave(projection, own);
        bk_long_lines_open(lines, own, source, line, long_rows_before(projection, line));
        line_forget(projection);
    }
    const uint32_t rows_max = long_rows_max(projection, source, line);
    const uint64_t version = own->version;
    if (rows_max == UINT32_MAX || own->is_edited) bk_long_line_step(own, source, rows_max);
    if (own->version != version) {
        line_forget(projection);
        // One that comes back has no guess here, or it is counted when somebody looks at its rows.
        if (is_there) projection->moves += 1;
    }
    if (bk_long_line_is_rough(own)) rough_add(projection, line);
    return own;
}

// The rows of a long line are other ones now, so the ones after it move.
static void long_publish(bk_projection *projection, const bk_long_line *own) {
    const bk_span span = bk_spans_at_line(&projection->spans, own->line);
    BK_ASSERT(own->used > 0);
    BK_ASSERT(own->rows > 0);
    if (span.kind == BK_SPAN_HIDDEN || span.kind == BK_SPAN_GUESS) return;
    BK_ASSERT(span.lines == 1);
    if (span.rows == own->rows) return;
    projection->measures += 1;
    const bk_spans_measure measure = {.line = own->line, .lines = 1, .rows = own->rows};
    bk_spans_measured(&projection->spans, &measure);
}

static bool long_is_late(const bk_projection *projection, const bk_long_line *own) {
    BK_ASSERT(projection->document != NULL);
    if (own->used == 0 || bk_long_line_is_exact(own)) return false;
    BK_ASSERT(own->line < bk_spans_lines(&projection->spans));
    return bk_projection_is_seen(projection, (bk_line){own->line});
}

static bool long_lines_are_late(const bk_projection *projection) {
    BK_ASSERT(projection->document != NULL);
    BK_ASSERT(projection->rough_lines == 0);
    for (uint32_t index = 0; index < BK_LONG_LINES; index += 1) {
        if (long_is_late(projection, &projection->long_lines.lines[index])) return true;
    }
    return false;
}

static uint32_t source_rows(
    bk_projection *projection, const bk_line_source *source, uint32_t line) {
    BK_ASSERT(source->start <= source->end);
    uint32_t rows = counted_get(projection, line);
    if (rows > 0) return rows;
    rows = 1;
    if (!bk_line_is_one_row(source)) {
        const bk_long_line *own = long_touch(projection, source, line);
        if (own != NULL) return own->rows;
        bk_line_walk walk = bk_line_walk_begin(source);
        bk_projection_counted counted = {.line = line};
        bk_wrapping_cut cut;
        while (bk_line_walk_next(source, &walk, UINT32_MAX, &cut)) {
            if (rows < BK_PROJECTION_COUNTED_ROWS) counted.cuts[rows - 1U] = cut;
            rows += 1;
        }
        BK_ASSERT(bk_line_walk_is_over(source, &walk));
        if (walk.is_rough) {
            rough_add(projection, line);
            return rows;
        }
        counted.rows = rows;
        *counted_of(projection, line) = counted;
        return rows;
    }
    *counted_of(projection, line) = (bk_projection_counted){.line = line, .rows = rows};
    return rows;
}

void bk_projection_unmeasure(bk_projection *projection, bk_line line) {
    const bk_span span = bk_spans_at_line(&projection->spans, line.at);
    BK_ASSERT(span.line <= line.at);
    BK_ASSERT(span.lines > 0);
    if (projection->measured > span.line) projection->measured = span.line;
}

// Some lines from one on that are seen, up to the end of its span. Gives the next one.
static uint32_t lines_measure(bk_projection *projection, uint32_t line) {
    const bk_span span = bk_spans_at_line(&projection->spans, line);
    BK_ASSERT(span.kind != BK_SPAN_HIDDEN);
    projection->measures += 1;
    if (span.extra.rows > 0) {
        // Its tall rows depend on where it wraps.
        bk_vertical_line_measure(projection, (bk_line){line});
        return line + 1U;
    }
    const uint32_t end = span.line + span.lines;
    if (projection->rules.row_width == 0) {
        // Nothing wraps, so nothing has to be read.
        const bk_spans_measure all = {
            .line = span.line, .lines = span.lines, .rows = span.lines, .is_even = true};
        bk_projection_unmeasure(projection, (bk_line){line});
        bk_spans_measured(&projection->spans, &all);
        return end;
    }
    const bk_reader reader = bk_document_reader(projection->document);
    bk_spans_measure measure = {.line = line, .is_even = true};
    uint32_t bytes = 0;
    uint32_t each = 0;
    while (line + measure.lines < end && bytes < STEP_BYTES) {
        uint32_t rows = counted_get(projection, line + measure.lines);
        bool is_long = false;
        if (rows == 0) {
            const bk_line_source source = line_read(projection, &reader, line + measure.lines);
            // Its rows may be other ones later, so it goes alone.
            is_long = bk_long_lines_has(&projection->long_lines, &source);
            if (is_long && measure.lines > 0) break;
            rows = source_rows(projection, &source, line + measure.lines);
            bytes += source.end - source.start + source.hint_bytes;
        }
        if (measure.lines == 0) each = rows;
        const bool is_even = measure.is_even && rows == each;
        const bool is_small = measure.lines < BK_SPAN_MIXED_LINES_MAX &&
                              measure.rows + rows <= BK_SPAN_MIXED_ROWS_MAX;
        // The lines before it are even, or are already as many as may go together.
        if (measure.lines > 0 && !is_even && !is_small) break;
        measure.is_even = is_even;
        measure.rows += rows;
        measure.lines += 1;
        bytes += 1U;
        if (is_long) {
            measure.is_even = false;
            break;
        }
    }
    BK_ASSERT(measure.lines > 0);
    bk_projection_unmeasure(projection, (bk_line){line});
    bk_spans_measured(&projection->spans, &measure);
    return line + measure.lines;
}

static uint32_t line_rows_count(bk_projection *projection, uint32_t line) {
    BK_ASSERT(projection->document != NULL);
    const uint32_t rows = counted_get(projection, line);
    if (rows > 0) return rows;
    const bk_reader reader = bk_document_reader(projection->document);
    const bk_line_source source = line_read(projection, &reader, line);
    BK_ASSERT(source.start <= source.end);
    return source_rows(projection, &source, line);
}

static bool found_is_right(const bk_projection *projection) {
    const bk_projection_found *found = &projection->found;
    BK_ASSERT(found->measures <= projection->measures);
    BK_ASSERT(found->hides <= projection->hides);
    return found->is_valid && found->measures == projection->measures &&
           found->hides == projection->hides;
}

static void found_set(bk_projection *projection, uint32_t line, uint32_t row, uint32_t rows) {
    BK_ASSERT(rows > 0);
    BK_ASSERT(row < bk_spans_rows(&projection->spans));
    projection->found = (bk_projection_found){.is_valid = true,
        .line = line,
        .row = row,
        .rows = rows,
        .measures = projection->measures,
        .hides = projection->hides};
}

// The first row of a line that is seen, and measures it if nobody did.
static uint32_t line_row(bk_projection *projection, uint32_t line) {
    bk_span span = bk_spans_at_line(&projection->spans, line);
    if (!bk_span_is_known(&span)) {
        (void)lines_measure(projection, line);
        span = bk_spans_at_line(&projection->spans, line);
    }
    BK_ASSERT(bk_span_is_known(&span));
    if (span.kind == BK_SPAN_EVEN)
        return span.row + ((line - span.line) * (span.rows / span.lines));
    bk_projection_found *found = &projection->found;
    const bool is_near = found_is_right(projection) && found->line >= span.line &&
                         found->line < line;
    uint32_t before = is_near ? found->line + 1U : span.line;
    uint32_t row = is_near ? found->row + found->rows : span.row;
    for (; before < line; before += 1) {
        const uint32_t rows = line_rows_count(projection, before);
        found_set(projection, before, row, rows);
        row += rows;
    }
    BK_ASSERT(row < span.row + span.rows);
    return row;
}

// One line ---------------------------------------------------------------------------------------

static void line_hints_load(bk_projection *projection, const bk_line_source *source) {
    BK_ASSERT(source->places_count <= projection->hints.marks.count_max);
    uint32_t before = 0;
    for (uint32_t index = 0; index < source->places_count; index += 1) {
        const bk_hint_place place = source->places[index];
        const bk_hint_entry *entry = bk_hints_entry(source->hints, place.index);
        projection->row_hints[index] = (bk_row_hint){.at = place.at - source->start,
            .before = before,
            .bytes = entry->bytes,
            .stops = (bk_hint_stops)entry->stops,
            .index = place.index};
        before += entry->bytes;
    }
    BK_ASSERT(before == source->hint_bytes);
}

// What somebody looks for in a line: one of its rows, or a byte with its hints. Or a byte of the
// text, while nobody knows the hints.
typedef struct line_goal {
    uint32_t row;
    uint32_t joined;
    uint32_t text;
    bk_affinity affinity; // Where two rows meet, a byte is in the second one unless it is left.
    bool is_row;
    bool is_text;
} line_goal;

static bool line_has(const bk_projection_line *own, const bk_wrapping_cut *cuts, line_goal goal) {
    const uint32_t count = own->rows.rows_count;
    BK_ASSERT(count <= BK_PROJECTION_ROWS);
    BK_ASSERT(goal.affinity <= BK_AFFINITY_RIGHT_OF_HINT);
    BK_ASSERT(!goal.is_text);
    if (count == 0) return false;
    if (goal.is_row) return goal.row >= own->first && goal.row - own->first < count;
    const uint32_t end = cuts[count - 1U].at;
    const bool is_left = goal.affinity == BK_AFFINITY_LEFT;
    if (goal.joined < own->joined || goal.joined > end) return false;
    if (goal.joined == own->joined && is_left && own->first > 0) return false;
    return goal.joined < end || is_left || own->has_end;
}

static void line_cut_add(bk_projection *projection, bk_wrapping_cut cut) {
    bk_projection_line *own = &projection->line;
    BK_ASSERT(!own->has_end);
    if (own->rows.rows_count == BK_PROJECTION_ROWS) {
        own->first += BK_PROJECTION_ROWS;
        own->joined = projection->cuts[BK_PROJECTION_ROWS - 1U].at;
        own->width = projection->cuts[BK_PROJECTION_ROWS - 1U].width;
        own->rows.rows_count = 0;
    }
    BK_ASSERT(cut.at >= own->joined);
    projection->cuts[own->rows.rows_count] = cut;
    own->rows.rows_count += 1;
}

uint32_t bk_projection_line_rows(bk_projection *projection, bk_line line) {
    BK_ASSERT(projection->document != NULL);
    BK_ASSERT(bk_spans_at_line(&projection->spans, line.at).kind != BK_SPAN_HIDDEN);
    return line_rows_count(projection, line.at);
}

// The rows of a long line from the part that has what somebody looks for. They go on in the next
// parts while they are counted. The last row of a part ends where the next one starts, right or
// not.
static void long_load(
    bk_projection *projection, const bk_line_source *source, bk_long_line *parts, line_goal goal) {
    bk_projection_line *own = &projection->line;
    const bk_long_goal there = {.row = goal.row,
        .joined = goal.joined,
        .is_row = goal.is_row,
        .is_left = goal.affinity == BK_AFFINITY_LEFT};
    const uint64_t version = parts->version;
    uint32_t part = bk_long_line_part(parts, source, &there);
    if (parts->version != version) projection->moves += 1;
    long_publish(projection, parts);
    if (bk_long_line_is_rough(parts)) rough_add(projection, own->line);
    if (goal.is_row && goal.row >= parts->rows) goal.row = parts->rows - 1U;
    own->first = bk_long_line_rows_before(parts, part);
    own->joined = parts->starts[part];
    own->width = parts->widths[part];
    const uint32_t bytes = source->end - source->start + source->hint_bytes;
    while (true) {
        bk_line_walk walk = bk_long_line_walk(parts, source, part);
        const uint32_t next = part + 1U;
        const bool is_last = next == parts->count;
        const bk_wrapping_cut last = {.at = is_last ? bytes : parts->starts[next],
            .width = is_last ? 0 : parts->widths[next]};
        bk_wrapping_cut cut = {.at = 0};
        bool is_over = false;
        // The last row may be empty: with only a hint that has no letters.
        while (!is_over && (is_last || cut.at < last.at)) {
            const bool is_full = own->rows.rows_count == BK_PROJECTION_ROWS;
            if (is_full && line_has(own, projection->cuts, goal)) return;
            is_over = !bk_line_walk_next(source, &walk, UINT32_MAX, &cut);
            if (is_over || (!is_last && cut.at > last.at)) cut = last;
            line_cut_add(projection, cut);
        }
        own->has_end = is_last;
        BK_ASSERT(line_has(own, projection->cuts, goal));
        if (is_last || (parts->flags[next] & BK_LONG_PART_COUNTED) == 0) return;
        const bk_wrapping_cut *cuts = projection->cuts;
        const uint32_t count = own->rows.rows_count;
        if (count > ROWS_AFTER) {
            const bool is_enough = goal.is_row ? own->first + count - goal.row > ROWS_AFTER
                                               : cuts[count - ROWS_AFTER].at > goal.joined;
            if (is_enough) return;
        }
        part = next;
    }
}

// Whether a byte of the text is after everything that is loaded with the first row, when the parts
// there are counted. Then loading that row would change nothing, and what it leaves is of no use.
static bool text_is_far(const bk_long_line *parts, uint32_t at) {
    BK_ASSERT(parts->count > 0);
    BK_ASSERT(at <= parts->text_bytes);
    uint32_t rows = 0;
    uint32_t part = 0;
    while (part < parts->count && rows <= ROWS_AFTER) {
        if ((parts->flags[part] & BK_LONG_PART_COUNTED) == 0) break;
        rows += parts->rows_of[part];
        part += 1;
    }
    if (part == 0 || part == parts->count) return false;
    // A part is counted up to where the next one starts.
    BK_ASSERT((parts->flags[part] & BK_LONG_PART_LOOSE) == 0);
    return at > parts->starts[part];
}

// Where a byte of the text is, now that the hints are known. In a long line it is the first row, if
// that one has to be looked at before.
static line_goal text_goal(
    const bk_projection_line *own, const bk_long_line *parts, line_goal goal) {
    BK_ASSERT(goal.is_text);
    BK_ASSERT(goal.text >= own->start);
    const uint32_t at = (goal.text < own->end ? goal.text : own->end) - own->start;
    if (parts != NULL && !text_is_far(parts, at)) return (line_goal){.is_row = true, .row = 0};
    const uint32_t joined = bk_line_rows_join(&own->rows, at, goal.affinity);
    return (line_goal){.joined = joined, .affinity = goal.affinity};
}

void bk_projection_line_finish(bk_projection *projection, bk_line line) {
    BK_ASSERT(projection->document != NULL);
    BK_ASSERT(bk_projection_is_seen(projection, line));
    const bk_reader reader = bk_document_reader(projection->document);
    const bk_line_source source = line_read(projection, &reader, line.at);
    if (bk_line_is_one_row(&source)) return;
    bk_long_line *own = long_touch(projection, &source, line.at);
    if (own == NULL || bk_long_line_is_exact(own)) return;
    bk_long_line_step(own, &source, UINT32_MAX);
    projection->moves += 1;
    line_forget(projection);
    if (bk_long_line_is_rough(own)) rough_add(projection, line.at);
    long_publish(projection, own);
}

// All the rows of the line that was read are here, so nobody has to count them again.
static void counted_keep(bk_projection *projection) {
    const bk_projection_line *own = &projection->line;
    const uint32_t rows = own->rows.rows_count;
    BK_ASSERT(own->first == 0);
    BK_ASSERT(own->has_end);
    if (rows > BK_PROJECTION_COUNTED_ROWS) return;
    bk_projection_counted *counted = counted_of(projection, own->line);
    counted->line = own->line;
    counted->rows = rows;
    for (uint32_t at = 0; at + 1U < rows; at += 1) counted->cuts[at] = projection->cuts[at];
}

// Leaves in `line` the rows that have what somebody looks for. If it is a row of a long line that
// is not there any more, now that it is counted, the last one.
static void line_load(bk_projection *projection, uint32_t line, line_goal goal) {
    bk_projection_line *own = &projection->line;
    if (own->is_valid && own->line == line && line_has(own, projection->cuts, goal)) return;
    const bk_reader reader = bk_document_reader(projection->document);
    const bk_line_source source = line_read(projection, &reader, line);
    const uint32_t counted = counted_get(projection, line);
    const bool is_counted = counted > 0 && counted <= BK_PROJECTION_COUNTED_ROWS;
    const bool is_one_row = counted == 1 || (counted == 0 && bk_line_is_one_row(&source));
    bk_long_line *parts = is_one_row || is_counted ? NULL : long_touch(projection, &source, line);
    line_hints_load(projection, &source);
    *own = (bk_projection_line){
        .is_valid = true,
        .line = line,
        .start = source.start,
        .end = source.end,
        .start_width = source.wrapping.start_width,
        .is_long = parts != NULL,
        .rows = {.hints = projection->row_hints,
            .cuts = projection->cuts,
            .hints_count = source.places_count},
    };
    if (goal.is_text) goal = text_goal(own, parts, goal);
    if (parts != NULL) {
        long_load(projection, &source, parts, goal);
        return;
    }
    for (uint32_t at = 0; is_counted && at + 1U < counted; at += 1) {
        line_cut_add(projection, counted_of(projection, line)->cuts[at]);
    }
    bool is_over = is_one_row || is_counted;
    bk_line_walk walk = {.at = 0};
    if (!is_over) walk = bk_line_walk_begin(&source);
    bk_wrapping_cut cut;
    while (!is_over) {
        // Full, and with what was asked: the rest of the line is not read.
        const bool is_full = own->rows.rows_count == BK_PROJECTION_ROWS;
        if (is_full && line_has(own, projection->cuts, goal)) break;
        is_over = !bk_line_walk_next(&source, &walk, UINT32_MAX, &cut);
        if (!is_over) line_cut_add(projection, cut);
    }
    if (walk.is_rough) rough_add(projection, line);
    if (!is_over) return;
    const uint32_t bytes = source.end - source.start + source.hint_bytes;
    line_cut_add(projection, (bk_wrapping_cut){.at = bytes});
    own->has_end = true;
    if (counted == 0 && !walk.is_rough && own->first == 0) counted_keep(projection);
    BK_ASSERT(line_has(own, projection->cuts, goal));
}

// Where the row starts in its line with hints. It is one of the ones in `line`.
static uint32_t line_row_start(const bk_projection_line *own, uint32_t row) {
    BK_ASSERT(own->is_valid);
    BK_ASSERT(row >= own->first);
    const uint32_t index = row - own->first;
    BK_ASSERT(index < own->rows.rows_count);
    return index == 0 ? own->joined : own->rows.cuts[index - 1U].at;
}

static uint32_t line_row_end(const bk_projection_line *own, uint32_t row) {
    BK_ASSERT(own->is_valid);
    BK_ASSERT(row >= own->first);
    BK_ASSERT(row - own->first < own->rows.rows_count);
    return own->rows.cuts[row - own->first].at;
}

// The row of a byte of the line with its hints, and where it is in it.
static bk_row_place line_place_of(
    bk_projection *projection, uint32_t line, uint32_t joined, bk_affinity affinity) {
    const line_goal goal = {.joined = joined, .affinity = affinity};
    line_load(projection, line, goal);
    const bk_projection_line *own = &projection->line;
    BK_ASSERT(own->line == line);
    uint32_t low = 0;
    uint32_t high = own->rows.rows_count - 1U;
    while (low < high) {
        const uint32_t middle = low + ((high - low) / 2U);
        const uint32_t end = own->rows.cuts[middle].at;
        if (end < joined || (end == joined && affinity != BK_AFFINITY_LEFT)) {
            low = middle + 1U;
        } else {
            high = middle;
        }
    }
    const uint32_t row = own->first + low;
    BK_ASSERT(joined >= line_row_start(own, row));
    return (bk_row_place){.row = row, .at = joined - line_row_start(own, row)};
}

// The object -------------------------------------------------------------------------------------

bk_projection bk_projection_create(bk_arena *arena, const bk_projection_limits *limits) {
    BK_ASSERT(limits->spans_max > 0);
    BK_ASSERT(limits->hints_max <= BK_MARKS_MAX);
    BK_ASSERT(limits->zones_max <= BK_ZONES_MAX);
    return (bk_projection){
        .spans = bk_spans_create(arena, limits->spans_max),
        .hints = bk_hints_create(arena, limits->hints_max, limits->hint_text_max),
        .heights = bk_heights_create(arena, limits->zones_max, limits->tall_max),
        .long_lines = bk_long_lines_create(arena, &limits->long_lines),
        .row_height = 1,
        .counted = bk_arena_take(arena, sizeof(bk_projection_counted) * BK_PROJECTION_COUNTED,
            alignof(bk_projection_counted)),
        .cuts = bk_arena_take(
            arena, sizeof(bk_wrapping_cut) * BK_PROJECTION_ROWS, alignof(bk_wrapping_cut)),
        .row_hints = bk_arena_take(
            arena, (uint64_t)sizeof(bk_row_hint) * limits->hints_max, alignof(bk_row_hint)),
    };
}

static void projection_forget(bk_projection *projection, uint32_t line) {
    BK_ASSERT(projection->document != NULL);
    line_forget(projection);
    bk_projection_unmeasure(projection, (bk_line){line});
}

// The rows of the lines that changed inside are a guess from now on.
static void guess_all(bk_projection *projection) {
    const uint32_t lines = projection->touched_lines;
    if (lines == 0) return;
    BK_ASSERT(projection->document != NULL);
    BK_ASSERT(lines <= bk_spans_lines(&projection->spans) - projection->touched);
    const bk_line first = {projection->touched};
    projection->touched_lines = 0;
    bk_projection_unmeasure(projection, first);
    bk_spans_lines_guess(&projection->spans, first.at, lines);
    bk_vertical_refresh(projection, first, lines);
}

// One line more that changed inside. The ones that are close go together, also with the lines
// between them: measuring those again costs less than to keep them apart.
static void guess_add(bk_projection *projection, uint32_t line) {
    BK_ASSERT(line < bk_spans_lines(&projection->spans));
    const uint32_t first = projection->touched;
    const uint32_t end = first + projection->touched_lines;
    const bool is_near = line + NEAR_LINES >= first && line <= end + NEAR_LINES;
    if (projection->touched_lines == 0 || !is_near) {
        guess_all(projection);
        projection->touched = line;
        projection->touched_lines = 1;
        return;
    }
    projection->touched = line < first ? line : first;
    projection->touched_lines = (line < end ? end : line + 1U) - projection->touched;
    BK_ASSERT(projection->touched_lines > 0);
}

// Whether a change stays in one line, and only its rows may be other ones. With something that has
// a height of its own, that may move too.
static bool change_is_simple(const bk_projection *projection, const bk_change *change) {
    const uint32_t line = change->start.of[BK_SUM_BREAKS];
    BK_ASSERT(line <= change->end_old.of[BK_SUM_BREAKS]);
    BK_ASSERT(line <= change->end_new.of[BK_SUM_BREAKS]);
    const bk_heights *heights = &projection->heights;
    if (heights->zones.count > 0 || heights->tall.count > 0) return false;
    return change->end_old.of[BK_SUM_BREAKS] == line && change->end_new.of[BK_SUM_BREAKS] == line;
}

static void projection_leave(
    void *context, const bk_reader *reader, const bk_change *change, bool moves_all) {
    bk_projection *projection = context;
    const uint32_t line = change->start.of[BK_SUM_BREAKS];
    BK_ASSERT(reader != NULL);
    BK_ASSERT(line < bk_spans_lines(&projection->spans));
    const bool is_simple = change_is_simple(projection, change);
    // The numbers of the lines may change next.
    if (!is_simple) guess_all(projection);
    // The marks go first: when the lines are looked at, they are already in their new place.
    for (uint32_t at = 0; at < BK_PROJECTION_MARKS; at += 1) {
        projection->own[at].leave(projection->own[at].context, reader, change, moves_all);
    }
    rough_forget(projection);
    line_forget(projection);
    if (!is_simple) projection_forget(projection, line);
    for (uint32_t at = 0; at < projection->over_count; at += 1) {
        projection->over[at].leave(projection->over[at].context, reader, change, moves_all);
    }
}

// What is kept of some lines that somebody read. Where each one starts is only asked for if there
// is one that changed.
static void read_lines_follow(
    bk_projection *projection, const bk_reader *reader, const bk_change *change) {
    const uint32_t line = change->start.of[BK_SUM_BREAKS];
    const uint32_t removed = change->end_old.of[BK_SUM_BREAKS] - line;
    const uint32_t added = change->end_new.of[BK_SUM_BREAKS] - line;
    BK_ASSERT(!projection->line.is_valid);
    BK_ASSERT(line < bk_line_count(reader));
    const bool is_inside = removed == 0 && added == 0;
    if (!is_inside) bk_escapes_lines_change(&projection->escapes, line, removed, added);
    const bool has_escapes = is_inside && bk_escapes_has_line(&projection->escapes, line);
    // With more lines or less, the ones after them have other numbers.
    const uint32_t last = is_inside ? line : UINT32_MAX;
    if (!has_escapes && !bk_long_lines_has_in(&projection->long_lines, line, last)) return;
    const uint32_t start = bk_line_start(reader, (bk_line){line}).of[BK_SUM_BYTES];
    const bk_long_change edit = {.line = line,
        .lines_removed = removed,
        .lines_added = added,
        .start = change->start.of[BK_SUM_BYTES] - start,
        .end_old = change->end_old.of[BK_SUM_BYTES] - start,
        .end_new = change->end_new.of[BK_SUM_BYTES] - start};
    bk_long_lines_change(&projection->long_lines, &edit);
    if (!has_escapes) return;
    const bk_escapes_edit one = {
        .line = line, .start = edit.start, .end_old = edit.end_old, .end_new = edit.end_new};
    bk_escapes_change(&projection->escapes, &one);
}

static void lines_follow(
    bk_projection *projection, const bk_reader *reader, const bk_change *change) {
    const uint32_t line = change->start.of[BK_SUM_BREAKS];
    const uint32_t removed = change->end_old.of[BK_SUM_BREAKS] - line;
    const uint32_t added = change->end_new.of[BK_SUM_BREAKS] - line;
    BK_ASSERT(projection->touched_lines == 0);
    BK_ASSERT(removed < bk_spans_lines(&projection->spans));
    // With more lines or less, the ones after them have other numbers.
    counted_forget(projection, line, removed == added ? added + 1U : UINT32_MAX);
    bk_spans_lines_change(&projection->spans, line, removed, added);
    const uint32_t lines = bk_line_count(reader);
    BK_ASSERT(bk_spans_lines(&projection->spans) == lines);
    // The only lines that were seen may be the ones that went away.
    if (bk_spans_rows(&projection->spans) == 0) {
        bk_spans_show(&projection->spans, 0, lines, BK_HIDDEN_BY_ALL);
        projection->shows_all += 1;
        projection->measured = 0;
        bk_vertical_refresh(projection, (bk_line){0}, lines);
    } else {
        bk_vertical_refresh(projection, (bk_line){line}, added + 1U);
    }
}

static void projection_follow(void *context, const bk_reader *reader, const bk_change *change) {
    bk_projection *projection = context;
    BK_ASSERT(projection->document != NULL);
    BK_ASSERT(projection->over_count <= BK_PROJECTION_OVER_MAX);
    for (uint32_t at = 0; at < BK_PROJECTION_MARKS; at += 1) {
        projection->own[at].follow(projection->own[at].context, reader, change);
    }
    read_lines_follow(projection, reader, change);
    if (change_is_simple(projection, change)) {
        const uint32_t line = change->start.of[BK_SUM_BREAKS];
        bk_projection_counted *counted = counted_of(projection, line);
        if (counted->line == line) counted->rows = 0;
        guess_add(projection, line);
    } else {
        lines_follow(projection, reader, change);
    }
    for (uint32_t at = 0; at < projection->over_count; at += 1) {
        projection->over[at].follow(projection->over[at].context, reader, change);
    }
}

static void projection_finish(void *context, const bk_reader *reader) {
    bk_projection *projection = context;
    BK_ASSERT(projection->document != NULL);
    BK_ASSERT(projection->over_count <= BK_PROJECTION_OVER_MAX);
    guess_all(projection);
    for (uint32_t at = 0; at < projection->over_count; at += 1) {
        const bk_follower *over = &projection->over[at];
        if (over->finish != NULL) over->finish(over->context, reader);
    }
}

bk_result bk_projection_attach(
    bk_projection *projection, bk_document *document, const bk_line_rules *rules) {
    BK_ASSERT(projection->document == NULL);
    BK_ASSERT(rules->widths.narrow > 0);
    projection->own[0] = bk_marks_follower(&projection->hints.marks);
    projection->own[1] = bk_marks_follower(&projection->heights.zones);
    projection->own[2] = bk_marks_follower(&projection->heights.tall);
    projection->over_count = 0;
    const bk_follower follower = {.context = projection,
        .leave = projection_leave,
        .follow = projection_follow,
        .finish = projection_finish};
    const bk_result result = bk_followers_add(document, &follower);
    if (result != BK_OK) return result;
    projection->document = document;
    projection->rules = *rules;
    projection->widths_seen = rules->letter_widths != NULL ? rules->letter_widths->changes : 0;
    const bk_reader reader = bk_document_reader(document);
    bk_spans_open(&projection->spans, bk_line_count(&reader));
    bk_long_lines_clear(&projection->long_lines);
    bk_escapes_clear(&projection->escapes);
    projection->measured = 0;
    projection->rough_lines = 0;
    projection->touched_lines = 0;
    counted_clear(projection);
    line_forget(projection);
    return BK_OK;
}

void bk_projection_detach(bk_projection *projection) {
    BK_ASSERT(projection != NULL);
    BK_ASSERT(projection->document != NULL);
    BK_ASSERT(projection->over_count == 0);
    bk_followers_remove(projection->document, projection);
    // They were of its text.
    bk_heights_clear(&projection->heights);
    bk_hints_clear(&projection->hints);
    projection->document = NULL;
}

void bk_projection_over_add(bk_projection *projection, const bk_follower *follower) {
    BK_ASSERT(projection->document != NULL);
    BK_ASSERT(projection->over_count < BK_PROJECTION_OVER_MAX);
    projection->over[projection->over_count] = *follower;
    projection->over_count += 1;
}

void bk_projection_over_remove(bk_projection *projection, const void *context) {
    BK_ASSERT(projection->over_count > 0);
    uint32_t kept = 0;
    for (uint32_t at = 0; at < projection->over_count; at += 1) {
        if (projection->over[at].context == context) continue;
        projection->over[kept] = projection->over[at];
        kept += 1;
    }
    BK_ASSERT(kept + 1U == projection->over_count);
    projection->over_count = kept;
}

// Counts whether the letters have other widths with some rules, which may be the ones of now.
static void widths_look(bk_projection *projection, const bk_line_rules *rules) {
    const bk_wrapping_widths *last = &projection->rules.widths;
    const bk_wrapping_widths *next = &rules->widths;
    const uint64_t changes = rules->letter_widths != NULL ? rules->letter_widths->changes : 0;
    BK_ASSERT(next->narrow > 0);
    bool is_same = last->narrow == next->narrow && last->wide == next->wide;
    is_same = is_same && last->control == next->control && last->tab_size == next->tab_size;
    is_same = is_same && projection->rules.letter_widths == rules->letter_widths;
    if (is_same && projection->widths_seen == changes) return;
    projection->widths += 1;
    projection->widths_seen = changes;
    BK_ASSERT(projection->widths > 0);
}

void bk_projection_rules_set(bk_projection *projection, const bk_line_rules *rules) {
    BK_ASSERT(projection->document != NULL);
    BK_ASSERT(rules->widths.narrow > 0);
    widths_look(projection, rules);
    projection->rules = *rules;
    projection->version += 1;
    projection->measured = 0;
    projection->rough_lines = 0;
    counted_clear(projection);
    line_forget(projection);
    bk_long_lines_clear(&projection->long_lines);
    bk_spans_stale(&projection->spans);
}

uint64_t bk_projection_seen_version(const bk_projection *projection) {
    BK_ASSERT(projection->document != NULL);
    BK_ASSERT(projection->measures <= UINT64_MAX - projection->moves);
    return projection->measures + projection->moves;
}

bool bk_projection_is_moving(const bk_projection *projection, bk_settling *settling) {
    const uint64_t version = bk_projection_seen_version(projection);
    BK_ASSERT(settling->turns < UINT32_MAX);
    BK_ASSERT(settling->turns == 0 || version >= settling->version);
    if (settling->turns > 0 && version == settling->version) return false;
    if (settling->turns == BK_SETTLING_TURNS_MAX) return false;
    settling->version = version;
    settling->turns += 1;
    return true;
}

bool bk_projection_is_rough(const bk_projection *projection) {
    BK_ASSERT(projection->document != NULL);
    BK_ASSERT(projection->rough_lines == 0 || projection->rules.letter_widths != NULL);
    return projection->rough_lines > 0;
}

bk_result bk_projection_widths_set(
    bk_projection *projection, const bk_letter_width *letters, uint32_t letters_count) {
    BK_ASSERT(projection->document != NULL);
    BK_ASSERT(projection->rules.letter_widths != NULL);
    bk_result result = BK_OK;
    bool has_other = false;
    for (uint32_t at = 0; at < letters_count && result == BK_OK; at += 1) {
        const bk_letter_width *letter = &letters[at];
        if (letter->font >= BK_FONTS || letter->bytes > BK_WIDTH_TEXT_BYTES) {
            result = BK_INVALID;
            continue;
        }
        bool is_other = false;
        result = bk_widths_set(projection->rules.letter_widths, (bk_font)letter->font, letter->text,
            letter->bytes, letter->width, &is_other);
        has_other = has_other || is_other;
    }
    widths_look(projection, &projection->rules);
    rough_forget(projection);
    projection->version += 1;
    counted_clear(projection);
    line_forget(projection);
    if (has_other) {
        projection->measured = 0;
        bk_long_lines_clear(&projection->long_lines);
        bk_spans_stale(&projection->spans);
    }
    return result;
}

// Some rows of a long line that is not right yet. False if there is none.
static bool long_step(bk_projection *projection) {
    BK_ASSERT(projection->document != NULL);
    BK_ASSERT(projection->rough_lines == 0);
    const bk_reader reader = bk_document_reader(projection->document);
    for (uint32_t index = 0; index < BK_LONG_LINES; index += 1) {
        bk_long_line *own = &projection->long_lines.lines[index];
        if (!long_is_late(projection, own)) continue;
        const bk_line line = {own->line};
        const bk_line_source source = line_read(projection, &reader, line.at);
        line_forget(projection);
        const bool is_long = !bk_line_is_one_row(&source) &&
                             bk_long_lines_has(&projection->long_lines, &source) &&
                             bk_long_line_is_of(own, &source);
        if (!is_long) {
            // An edit made it another line, and nobody looked at it since then.
            bk_long_line_clear(own);
            return true;
        }
        bk_long_line_step(own, &source, long_rows_max(projection, &source, own->line));
        projection->moves += 1;
        if (bk_long_line_is_rough(own)) rough_add(projection, own->line);
        long_publish(projection, own);
        return true;
    }
    return false;
}

bool bk_projection_step(bk_projection *projection) {
    BK_ASSERT(projection->document != NULL);
    const uint32_t lines = bk_spans_lines(&projection->spans);
    BK_ASSERT(projection->measured <= lines);
    if (projection->rough_lines > 0) return true;
    if (long_step(projection)) return true;
    // Spans that are known cost little, but there may be many.
    for (uint32_t skipped = 0; skipped < 64 && projection->measured < lines; skipped += 1) {
        const bk_span span = bk_spans_at_line(&projection->spans, projection->measured);
        if (span.kind == BK_SPAN_GUESS) {
            const uint32_t next = lines_measure(projection, projection->measured);
            // If it is lower, a long line that was not right yet had to leave.
            if (projection->measured >= span.line) projection->measured = next;
            break;
        }
        projection->measured = span.line + span.lines;
    }
    if (projection->measured < lines || projection->rough_lines > 0) return true;
    return long_lines_are_late(projection);
}

uint32_t bk_projection_rows(const bk_projection *projection) {
    const uint32_t rows = bk_spans_rows(&projection->spans);
    BK_ASSERT(projection->document != NULL);
    BK_ASSERT(rows > 0);
    return rows;
}

// Hidden lines -----------------------------------------------------------------------------------

bool bk_projection_is_seen(const bk_projection *projection, bk_line line) {
    BK_ASSERT(projection->document != NULL);
    BK_ASSERT(line.at < bk_spans_lines(&projection->spans));
    return bk_spans_at_line(&projection->spans, line.at).kind != BK_SPAN_HIDDEN;
}

static bool projection_has_room(const bk_projection *projection, uint32_t more) {
    BK_ASSERT(projection->document != NULL);
    // Each zone may end alone in a line, and in the middle of a hidden range.
    const uint32_t kept = 2U * projection->heights.zones.count_max;
    BK_ASSERT(kept <= 2U * BK_ZONES_MAX);
    return bk_spans_has_room(&projection->spans, kept + more);
}

bool bk_projection_has_room(const bk_projection *projection) {
    BK_ASSERT(projection->document != NULL);
    BK_ASSERT(projection->spans.root != BK_TREE_NONE);
    return projection_has_room(projection, 1);
}

bool bk_projection_has_room_to_hide(const bk_projection *projection) {
    BK_ASSERT(projection->document != NULL);
    BK_ASSERT(projection->spans.root != BK_TREE_NONE);
    return projection_has_room(projection, 2);
}

// After some lines are hidden or shown. A zone is seen if what is after it is.
static void seen_refresh(bk_projection *projection, uint32_t line, uint32_t lines) {
    BK_ASSERT(lines > 0);
    BK_ASSERT(line < bk_spans_lines(&projection->spans));
    const uint32_t first = line > 0 ? line - 1U : 0;
    bk_vertical_refresh(projection, (bk_line){first}, line + lines - first);
}

bk_result bk_projection_hide(bk_projection *projection, bk_line line, uint32_t lines, uint32_t by) {
    const uint32_t total = bk_spans_lines(&projection->spans);
    BK_ASSERT(line.at < total);
    BK_ASSERT(lines <= total - line.at);
    if (lines == 0) return BK_OK;
    // Rows of the lines before and after the ones that go.
    const bk_span first = bk_spans_at_line(&projection->spans, line.at);
    const uint32_t end = line.at + lines;
    bool is_some_seen = first.row > 0 || (first.kind != BK_SPAN_HIDDEN && first.line < line.at);
    if (!is_some_seen && end < total) {
        const bk_span last = bk_spans_at_line(&projection->spans, end);
        const uint32_t rows = bk_spans_rows(&projection->spans);
        is_some_seen = last.kind != BK_SPAN_HIDDEN || last.row < rows;
    }
    if (!is_some_seen) return BK_INVALID;
    const uint32_t more = bk_spans_hide_more(&projection->spans, line.at, lines, by);
    if (!projection_has_room(projection, more)) return BK_LIMIT_REACHED;
    projection_forget(projection, line.at);
    projection->hides += 1;
    bk_spans_hide(&projection->spans, line.at, lines, by);
    seen_refresh(projection, line.at, lines);
    return BK_OK;
}

bk_result bk_projection_show(bk_projection *projection, bk_line line, uint32_t lines, uint32_t by) {
    BK_ASSERT(line.at < bk_spans_lines(&projection->spans));
    BK_ASSERT(lines <= bk_spans_lines(&projection->spans) - line.at);
    if (lines == 0) return BK_OK;
    // In the middle of a hidden range, one becomes two.
    const uint32_t more = bk_spans_show_more(&projection->spans, line.at, lines, by);
    if (more > 0 && !projection_has_room(projection, more)) return BK_LIMIT_REACHED;
    projection_forget(projection, line.at);
    projection->hides += 1;
    bk_spans_show(&projection->spans, line.at, lines, by);
    seen_refresh(projection, line.at, lines);
    return BK_OK;
}

// Hints ------------------------------------------------------------------------------------------

// The line that a hint is in: where its mark starts or ends. It is there now, or it is going away.
static void hint_forget(bk_projection *projection, bk_mark hint, bool is_going) {
    const bk_mark_range range = bk_marks_range(&projection->hints.marks, hint);
    const bk_hint_entry *entry = bk_hints_entry(&projection->hints, hint.index);
    const bool is_after = entry->is_after;
    const bk_reader reader = bk_document_reader(projection->document);
    const bk_byte place = {is_after ? range.end : range.start};
    const uint32_t line = bk_reader_place(&reader, place).of[BK_SUM_BREAKS];
    BK_ASSERT(line < bk_spans_lines(&projection->spans));
    projection->version += 1;
    counted_of(projection, line)->rows = 0;
    projection_forget(projection, line);
    const uint32_t at = place.at - bk_line_start(&reader, (bk_line){line}).of[BK_SUM_BYTES];
    BK_ASSERT(entry->bytes <= BK_HINT_BYTES_MAX);
    const int32_t bytes = (int32_t)entry->bytes;
    const bk_long_change change = {.line = line,
        .start = at,
        .end_old = at,
        .end_new = at,
        .hints = is_going ? -1 : 1,
        .hint_bytes = is_going ? -bytes : bytes};
    bk_long_lines_change(&projection->long_lines, &change);
    bk_spans_lines_change(&projection->spans, line, 0, 0);
    BK_ASSERT(!projection->line.is_valid);
}

bk_result bk_projection_hint_add(
    bk_projection *projection, const bk_hint_options *options, bk_mark *added) {
    BK_ASSERT(projection->document != NULL);
    BK_ASSERT(options != NULL);
    const bk_result result = bk_hints_add(&projection->hints, options, added);
    if (result == BK_OK) hint_forget(projection, *added, false);
    return result;
}

void bk_projection_hint_remove(bk_projection *projection, bk_mark hint) {
    BK_ASSERT(projection->document != NULL);
    BK_ASSERT(bk_marks_is_used(&projection->hints.marks, hint));
    hint_forget(projection, hint, true);
    bk_hints_remove(&projection->hints, hint);
}

// Places -----------------------------------------------------------------------------------------

// The last line that is seen before a hidden one, or `UINT32_MAX`.
static uint32_t line_seen_before(const bk_projection *projection, uint32_t line) {
    uint32_t end = line + 1U;
    while (end > 0) {
        const bk_span span = bk_spans_at_line(&projection->spans, end - 1U);
        BK_ASSERT(span.line < end);
        if (span.kind != BK_SPAN_HIDDEN) return end - 1U;
        end = span.line;
    }
    BK_ASSERT(end == 0);
    return UINT32_MAX;
}

uint32_t bk_projection_line_seen(const bk_projection *projection, uint32_t line, bool is_up) {
    const uint32_t lines = bk_spans_lines(&projection->spans);
    BK_ASSERT(projection->document != NULL);
    BK_ASSERT(line <= lines);
    if (is_up) return line_seen_before(projection, line);
    while (line < lines) {
        const bk_span span = bk_spans_at_line(&projection->spans, line);
        if (span.kind != BK_SPAN_HIDDEN) return line;
        line = span.line + span.lines;
    }
    return UINT32_MAX;
}

void bk_projection_measure(bk_projection *projection, bk_line line, uint32_t around) {
    const uint32_t lines = bk_spans_lines(&projection->spans);
    BK_ASSERT(line.at < lines);
    BK_ASSERT(projection->document != NULL);
    bk_spans_near near = {.line_end = 0};
    // First, how far it goes back.
    uint32_t first = line.at;
    for (uint32_t before = 0; before < around && first > 0;) {
        const bk_span span = bk_spans_near_line(&projection->spans, first - 1U, &near);
        const uint32_t there = first - span.line;
        const bool is_hidden = span.kind == BK_SPAN_HIDDEN;
        const uint32_t taken = is_hidden || there < around - before ? there : around - before;
        first -= taken;
        if (!is_hidden) before += taken;
    }
    uint32_t rest = around;
    while (first < lines && (first <= line.at || rest > 0)) {
        const bk_span span = bk_spans_near_line(&projection->spans, first, &near);
        uint32_t next = span.line + span.lines;
        const bool is_hidden = span.kind == BK_SPAN_HIDDEN;
        if (span.kind == BK_SPAN_GUESS) {
            next = lines_measure(projection, first);
            near.line_end = 0;
        }
        BK_ASSERT(next > first);
        const uint32_t from = first > line.at ? first : line.at + 1U;
        const uint32_t after = next > from && !is_hidden ? next - from : 0;
        rest = after < rest ? rest - after : 0;
        first = next;
    }
}

// Where a byte of the text is in a line. Past its end, there.
static bk_row_place line_text_place(
    bk_projection *projection, uint32_t line, uint32_t byte, bk_affinity affinity) {
    const bk_projection_line *own = &projection->line;
    // Any of its rows has all the hints.
    if (!own->is_valid || own->line != line) {
        line_load(
            projection, line, (line_goal){.is_text = true, .text = byte, .affinity = affinity});
    }
    BK_ASSERT(byte >= own->start);
    const uint32_t at = (byte < own->end ? byte : own->end) - own->start;
    BK_ASSERT(at <= own->end);
    const uint32_t joined = bk_line_rows_join(&own->rows, at, affinity);
    return line_place_of(projection, line, joined, affinity);
}

uint32_t bk_projection_line_row(
    bk_projection *projection, bk_line line, bk_byte place, bk_affinity affinity) {
    BK_ASSERT(projection->document != NULL);
    BK_ASSERT(affinity <= BK_AFFINITY_RIGHT_OF_HINT);
    return line_text_place(projection, line.at, place.at, affinity).row;
}

bk_view_place bk_projection_place_of(
    bk_projection *projection, bk_byte place, bk_affinity affinity) {
    BK_ASSERT(projection->document != NULL);
    BK_ASSERT(affinity <= BK_AFFINITY_RIGHT_OF_HINT);
    const bk_reader reader = bk_document_reader(projection->document);
    const uint32_t line = bk_reader_place(&reader, place).of[BK_SUM_BREAKS];
    const uint32_t seen = line_seen_before(projection, line);
    // Everything before is hidden too. Monaco goes to its first row, whatever it has.
    if (seen == UINT32_MAX) return (bk_view_place){.row = 0, .at = 0};
    // First what is before it, as that may count the rows of the line again.
    const uint32_t first = line_row(projection, seen);
    const bk_row_place found = line_text_place(projection, seen, place.at, affinity);
    return (bk_view_place){.row = first + found.row, .at = found.at};
}

typedef struct seen_row {
    uint32_t row; // Of the view.
    uint32_t line;
    uint32_t row_in_line;
} seen_row;

// As far in the lines as `row` is in the rows.
static uint32_t line_guess(uint32_t row, uint32_t rows, uint32_t lines) {
    BK_ASSERT(row < rows);
    BK_ASSERT(lines > 0);
    BK_ASSERT(lines <= BK_SPAN_LINES_MAX);
    if (rows == lines) return row;
    // With 16 bits the product fits. It is a guess, so what is lost does not matter.
    while (rows > UINT16_MAX) {
        rows /= 2U;
        row /= 2U;
    }
    const uint32_t line = row * lines / rows;
    return line < lines ? line : lines - 1U;
}

// The line of a row. If it is in a guess, the line that may have it is measured, and the answer is
// the row of that line that is closest.
static seen_row row_find(bk_projection *projection, uint32_t row) {
    BK_ASSERT(row < bk_projection_rows(projection));
    const bk_projection_found *last = &projection->found;
    if (found_is_right(projection) && row >= last->row && row - last->row < last->rows) {
        return (seen_row){.row = row, .line = last->line, .row_in_line = row - last->row};
    }
    bk_span span = bk_spans_at_row(&projection->spans, row);
    BK_ASSERT(span.kind != BK_SPAN_HIDDEN);
    if (span.kind == BK_SPAN_EVEN || (span.kind == BK_SPAN_TOTAL && span.lines == 1)) {
        const uint32_t each = span.rows / span.lines;
        const uint32_t before = (row - span.row) / each;
        const uint32_t first = span.row + (before * each);
        found_set(projection, span.line + before, first, each);
        return (seen_row){.row = row, .line = span.line + before, .row_in_line = row - first};
    }
    if (bk_span_is_known(&span)) {
        const bk_projection_found *found = last;
        const bool is_near = found_is_right(projection) && found->row <= row &&
                             found->line >= span.line && found->line - span.line < span.lines;
        uint32_t line = is_near ? found->line : span.line;
        uint32_t first = is_near ? found->row : span.row;
        uint32_t rows = is_near ? found->rows : line_rows_count(projection, line);
        while (first + rows <= row) {
            first += rows;
            line += 1;
            BK_ASSERT(line < span.line + span.lines);
            rows = line_rows_count(projection, line);
        }
        found_set(projection, line, first, rows);
        return (seen_row){.row = row, .line = line, .row_in_line = row - first};
    }
    const uint32_t line = span.line + line_guess(row - span.row, span.rows, span.lines);
    const uint32_t first = line_row(projection, line);
    const uint32_t rows = line_rows_count(projection, line);
    uint32_t in_line = row > first ? row - first : 0;
    if (in_line >= rows) in_line = rows - 1U;
    return (seen_row){.row = first + in_line, .line = line, .row_in_line = in_line};
}

bk_view_row bk_projection_row(bk_projection *projection, uint32_t row) {
    seen_row found = row_find(projection, row);
    line_load(projection, found.line, (line_goal){.is_row = true, .row = found.row_in_line});
    const bk_projection_line *own = &projection->line;
    BK_ASSERT(own->line == found.line);
    const uint32_t rows_end = own->first + own->rows.rows_count;
    if (found.row_in_line >= rows_end) {
        // Now that its part is counted, its line has less rows.
        BK_ASSERT(own->has_end);
        found.row -= found.row_in_line - (rows_end - 1U);
        found.row_in_line = rows_end - 1U;
    }
    const uint32_t start = line_row_start(own, found.row_in_line);
    const uint32_t end = line_row_end(own, found.row_in_line);
    BK_ASSERT(start <= end);
    const uint32_t row_last = own->first + own->rows.rows_count - 1U;
    const uint32_t index = found.row_in_line - own->first;
    return (bk_view_row){
        .row = found.row,
        .line = found.line,
        .row_in_line = found.row_in_line,
        .joined = start,
        .bytes = end - start,
        .width_before = index == 0 ? own->width : own->rows.cuts[index - 1U].width,
        .start_width = found.row_in_line > 0 ? own->start_width : 0,
        .is_last = own->has_end && found.row_in_line == row_last,
    };
}

bk_byte bk_projection_text_at(bk_projection *projection, bk_view_place place) {
    const bk_view_row row = bk_projection_row(projection, place.row);
    const bk_projection_line *own = &projection->line;
    BK_ASSERT(own->line == row.line);
    const uint32_t at = place.at < row.bytes ? place.at : row.bytes;
    const uint32_t joined = line_row_start(own, row.row_in_line) + at;
    const uint32_t byte = bk_line_rows_split(&own->rows, joined);
    BK_ASSERT(byte <= own->end - own->start);
    return (bk_byte){own->start + byte};
}

// The bytes of all the hints of a line.
static uint32_t line_hints_bytes(const bk_line_rows *rows) {
    if (rows->hints_count == 0) return 0;
    const bk_row_hint *last = &rows->hints[rows->hints_count - 1U];
    BK_ASSERT(last->bytes <= BK_HINT_BYTES_MAX);
    BK_ASSERT(last->before <= UINT32_MAX - last->bytes);
    return last->before + last->bytes;
}

uint32_t bk_projection_aside(bk_projection *projection, bk_view_place place) {
    const bk_view_row row = bk_projection_row(projection, place.row);
    const bk_projection_line *own = &projection->line;
    BK_ASSERT(own->line == row.line);
    const uint32_t at = place.at < row.bytes ? place.at : row.bytes;
    const uint32_t joined = row.joined + at;
    const uint32_t byte = bk_line_rows_split(&own->rows, joined);
    const uint32_t usual = bk_line_rows_join(&own->rows, byte, BK_AFFINITY_NONE);
    BK_ASSERT(usual <= joined);
    BK_ASSERT(joined - usual <= UINT32_MAX / 2U);
    // At a cut, the end of a row and not the start of the next one.
    const bool is_end = at == row.bytes && !row.is_last;
    return ((joined - usual) * 2U) + (is_end ? 1U : 0U);
}

// Where an `aside` is, in the line of the projection with its hints. False if it is of no use: the
// line is hidden, or its hints are not the ones that it had.
static bool line_aside(
    const bk_projection_line *own, bk_byte place, uint32_t usual, uint32_t aside, uint32_t *there) {
    const uint32_t line_bytes = own->end - own->start + line_hints_bytes(&own->rows);
    BK_ASSERT(usual <= line_bytes);
    if (aside / 2U > line_bytes - usual) return false;
    *there = usual + (aside / 2U);
    BK_ASSERT(*there <= line_bytes);
    return own->start + bk_line_rows_split(&own->rows, *there) == place.at;
}

bk_view_place bk_projection_place_aside(bk_projection *projection, bk_byte place, uint32_t aside) {
    bk_view_place seen = bk_projection_place_of(projection, place, BK_AFFINITY_NONE);
    const bk_view_row row = bk_projection_row(projection, seen.row);
    BK_ASSERT(projection->line.line == row.line);
    uint32_t there = 0;
    if (aside > 0 && line_aside(&projection->line, place, row.joined + seen.at, aside, &there)) {
        const bk_affinity affinity = aside % 2U == 1U ? BK_AFFINITY_LEFT : BK_AFFINITY_NONE;
        const bk_row_place found = line_place_of(projection, row.line, there, affinity);
        BK_ASSERT(projection->line.line == row.line);
        seen = (bk_view_place){.row = row.row - row.row_in_line + found.row, .at = found.at};
    }
    return seen;
}

bk_view_place bk_projection_stop(
    bk_projection *projection, bk_view_place place, bk_affinity affinity) {
    BK_ASSERT(affinity <= BK_AFFINITY_RIGHT_OF_HINT);
    const bk_view_row row = bk_projection_row(projection, place.row);
    const bk_projection_line *own = &projection->line;
    BK_ASSERT(own->line == row.line);
    const uint32_t first = row.row - row.row_in_line;
    const uint32_t at = place.at < row.bytes ? place.at : row.bytes;
    const uint32_t joined = line_row_start(own, row.row_in_line) + at;
    const uint32_t left = bk_line_rows_leave(&own->rows, joined, affinity);
    const bool is_start = affinity == BK_AFFINITY_LEFT && at == 0 && row.row_in_line > 0;
    const bool is_end = affinity == BK_AFFINITY_RIGHT && at == row.bytes && !row.is_last;
    if (left == joined && !is_start && !is_end) {
        return (bk_view_place){.row = row.row, .at = at};
    }
    const bk_row_place found = line_place_of(projection, row.line, left, affinity);
    return (bk_view_place){.row = first + found.row, .at = found.at};
}

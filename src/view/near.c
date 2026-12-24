#include "view/near.h"

#include "base/assert.h"
#include "base/units.h"
#include "text/document.h"
#include "text/positions.h"
#include "text/reader.h"
#include "view/projection.h"
#include "view/scroll.h"
#include "view/spans.h"

#include <stdbool.h>
#include <stddef.h>
#include <stdint.h>

#define ROWS_AROUND_MIN 20U

// Some lines, with the last one.
typedef struct near_lines {
    uint32_t first;
    uint32_t last;
} near_lines;

typedef struct near_answer {
    blk_range *ranges;
    uint32_t max;
    uint32_t count;
} near_answer;

typedef struct near_walk {
    near_answer answer;
    near_lines wide; // The last ones, which others may join.
    uint32_t lines_more;
    bool has_wide;
} near_walk;

// Rows that were a guess may be measured on the way. False then: the ones after them are others.
static bool lines_near_try(bk_scroll *scroll, bk_projection *projection, near_lines *lines) {
    const bk_scroll_window window = bk_scroll_window_get(scroll);
    BK_ASSERT(window.first <= window.last);
    BK_ASSERT(projection->row_height > 0);
    const uint64_t version = bk_projection_seen_version(projection);
    // As many as fit in the screen, also if fewer are seen because of a zone.
    const uint32_t half = projection->row_height / 2U;
    const uint32_t seen = (scroll->options.height + half) / projection->row_height;
    const uint32_t around = seen < ROWS_AROUND_MIN ? ROWS_AROUND_MIN : seen;
    const uint32_t top = window.first_whole;
    const uint32_t rows = bk_projection_rows(projection);
    const uint32_t bottom = window.last_whole;
    const uint32_t after = rows - 1U - bottom;
    lines->first = bk_projection_row(projection, top < around ? 0 : top - around).line;
    if (bk_projection_seen_version(projection) != version) return false;
    lines->last = bk_projection_row(projection, bottom + (after < around ? after : around)).line;
    return bk_projection_seen_version(projection) == version;
}

static near_lines lines_near(bk_scroll *scroll, bk_projection *projection) {
    near_lines lines = {0};
    // Each turn measures lines that were a guess, so it ends.
    while (!lines_near_try(scroll, projection, &lines)) continue;
    BK_ASSERT(lines.first <= lines.last);
    BK_ASSERT(lines.last < bk_spans_total(&projection->spans).lines);
    return lines;
}

static void near_add(near_answer *answer, const bk_reader *reader, near_lines lines) {
    BK_ASSERT(lines.first <= lines.last);
    BK_ASSERT(lines.last < bk_line_count(reader));
    if (answer->count < answer->max) {
        answer->ranges[answer->count] = (blk_range){
            .start = bk_reader_line(reader, (bk_line){lines.first}).start,
            .end = bk_reader_line(reader, (bk_line){lines.last}).end};
    }
    answer->count += 1;
}

// The lines that are seen one after another, with some more to each side.
static void near_join(near_walk *walk, const bk_reader *reader, near_lines seen) {
    BK_ASSERT(seen.first <= seen.last);
    BK_ASSERT(seen.last < bk_line_count(reader));
    const uint32_t more = walk->lines_more;
    const uint32_t after = bk_line_count(reader) - 1U - seen.last;
    const near_lines lines = {.first = seen.first < more ? 0 : seen.first - more,
        .last = seen.last + (after < more ? after : more)};
    // Monaco joins two ranges only if a place is in both, and between lines there is none.
    if (walk->has_wide && lines.first <= walk->wide.last) {
        walk->wide.last = lines.last;
        return;
    }
    if (walk->has_wide) near_add(&walk->answer, reader, walk->wide);
    walk->wide = lines;
    walk->has_wide = true;
}

uint32_t bk_near_ranges(bk_scroll *scroll, bk_projection *projection, uint32_t lines_more,
    blk_range *ranges, uint32_t ranges_max) {
    BK_ASSERT(projection->document != NULL);
    BK_ASSERT(ranges != NULL || ranges_max == 0);
    const near_lines near = lines_near(scroll, projection);
    const bk_reader reader = bk_document_reader(projection->document);
    near_walk walk = {.answer = {.ranges = ranges, .max = ranges_max}, .lines_more = lines_more};
    // Only hidden lines cut it: the other spans are how the lines were measured.
    near_lines seen = {0};
    bool has_seen = false;
    uint32_t line = near.first;
    while (line <= near.last) {
        const bk_span span = bk_spans_at_line(&projection->spans, line);
        const uint32_t next = span.line + span.lines;
        BK_ASSERT(next > line);
        if (span.kind == BK_SPAN_HIDDEN) {
            if (has_seen) near_join(&walk, &reader, seen);
            has_seen = false;
        } else {
            if (!has_seen) seen.first = line;
            seen.last = next - 1U < near.last ? next - 1U : near.last;
            has_seen = true;
        }
        line = next;
    }
    if (has_seen) near_join(&walk, &reader, seen);
    if (walk.has_wide) near_add(&walk.answer, &reader, walk.wide);
    BK_ASSERT(walk.answer.count > 0);
    return walk.answer.count;
}

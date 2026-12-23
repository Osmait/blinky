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

static near_lines lines_near(bk_scroll *scroll, bk_projection *projection) {
    const bk_scroll_window window = bk_scroll_window_get(scroll);
    BK_ASSERT(window.first <= window.last);
    BK_ASSERT(projection->row_height > 0);
    // As many as fit in the screen, also if fewer are seen because of a zone.
    const uint32_t half = projection->row_height / 2U;
    const uint32_t seen = (scroll->options.height + half) / projection->row_height;
    const uint32_t around = seen < ROWS_AROUND_MIN ? ROWS_AROUND_MIN : seen;
    const uint32_t top = window.first_whole;
    const uint32_t first = top < around ? 0 : top - around;
    const uint32_t rows = bk_projection_rows(projection);
    const uint32_t bottom = window.last_whole;
    const uint32_t after = rows - 1U - bottom;
    const uint32_t last = bottom + (after < around ? after : around);
    BK_ASSERT(first <= last);
    const near_lines lines = {.first = bk_projection_row(projection, first).line,
        .last = bk_projection_row(projection, last).line};
    // Rows that were a guess are measured on the way, and the second one may come before.
    return lines.first <= lines.last ? lines : (near_lines){lines.first, lines.first};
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

uint32_t bk_near_ranges(bk_scroll *scroll, bk_projection *projection, uint32_t lines_more,
    blk_range *ranges, uint32_t ranges_max) {
    BK_ASSERT(projection->document != NULL);
    BK_ASSERT(ranges != NULL || ranges_max == 0);
    const near_lines near = lines_near(scroll, projection);
    const bk_reader reader = bk_document_reader(projection->document);
    const uint32_t line_last = bk_line_count(&reader) - 1U;
    near_answer answer = {.ranges = ranges, .max = ranges_max};
    near_lines wide = {0};
    bool has_wide = false;
    uint32_t line = near.first;
    while (line <= near.last) {
        const bk_span span = bk_spans_at_line(&projection->spans, line);
        const uint32_t next = span.line + span.lines;
        BK_ASSERT(next > line);
        if (span.kind != BK_SPAN_HIDDEN) {
            const uint32_t last = next - 1U < near.last ? next - 1U : near.last;
            const uint32_t after = line_last - last;
            const near_lines more = {.first = line < lines_more ? 0 : line - lines_more,
                .last = last + (after < lines_more ? after : lines_more)};
            // Monaco joins two ranges only if a place is in both, and between lines there is none.
            const bool is_joined = has_wide && more.first <= wide.last;
            if (has_wide && !is_joined) near_add(&answer, &reader, wide);
            wide = is_joined ? (near_lines){wide.first, more.last} : more;
            has_wide = true;
        }
        line = next;
    }
    if (has_wide) near_add(&answer, &reader, wide);
    BK_ASSERT(answer.count > 0);
    return answer.count;
}

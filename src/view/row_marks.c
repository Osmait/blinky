#include "view/row_marks.h"

#include "base/assert.h"
#include "base/sort.h"
#include "base/units.h"
#include "edit/rows.h"
#include "text/blocks.h"
#include "text/document.h"
#include "text/marks.h"
#include "text/positions.h"
#include "text/reader.h"
#include "view/decorations.h"
#include "view/layers.h"
#include "view/line_rows.h"
#include "view/projection.h"
#include "view/row_pieces.h"
#include "view/spans.h"

#include <stdbool.h>
#include <stdint.h>

// The last byte that is seen at the end of this line: its own, or the one of the last line that is
// hidden after it.
static uint32_t line_end_seen(const bk_projection *projection, const bk_view_row *row) {
    const bk_projection_line *own = &projection->line;
    const uint32_t lines = bk_spans_lines(&projection->spans);
    BK_ASSERT(own->line == row->line);
    BK_ASSERT(row->line < lines);
    if (!row->is_last) return own->end;
    uint32_t next = row->line + 1U;
    while (next < lines) {
        const bk_span span = bk_spans_at_line(&projection->spans, next);
        if (span.kind != BK_SPAN_HIDDEN) break;
        next = span.line + span.lines;
    }
    if (next == row->line + 1U) return own->end;
    const bk_reader reader = bk_document_reader(projection->document);
    return bk_line_end(&reader, (bk_line){next - 1U}).of[BK_SUM_BYTES];
}

// Where this line starts, or the first one of the lines that are hidden just before it.
static uint32_t line_start_seen(const bk_projection *projection, const bk_view_row *row) {
    const bk_projection_line *own = &projection->line;
    BK_ASSERT(own->line == row->line);
    if (row->row_in_line > 0 || row->line == 0) return own->start;
    uint32_t first = row->line;
    while (first > 0) {
        const bk_span span = bk_spans_at_line(&projection->spans, first - 1U);
        if (span.kind != BK_SPAN_HIDDEN) break;
        first = span.line;
    }
    if (first == row->line) return own->start;
    const bk_reader reader = bk_document_reader(projection->document);
    const uint32_t start = bk_line_start(&reader, (bk_line){first}).of[BK_SUM_BYTES];
    BK_ASSERT(start < own->start);
    return start;
}

bool bk_row_range_of(const bk_projection *projection, const bk_view_row *row, bk_mark_range range,
    bk_row_decoration *found) {
    const bk_projection_line *own = &projection->line;
    BK_ASSERT(own->line == row->line);
    BK_ASSERT(range.start <= range.end);
    if (range.start > own->end || range.end < own->start) return false;
    const uint32_t row_end = row->joined + row->bytes;
    const bool is_empty = range.start == range.end;
    uint32_t start = row->joined;
    uint32_t flags = 0;
    if (range.start >= own->start) {
        const uint32_t at = range.start - own->start;
        const uint32_t joined = bk_line_rows_join(&own->rows, at, BK_AFFINITY_RIGHT);
        if (joined > row_end || (joined == row_end && !row->is_last)) return false;
        if (joined >= row->joined) flags |= BK_ROW_STARTS;
        if (joined >= row->joined) start = joined;
        if (is_empty && joined < row->joined) return false;
    }
    uint32_t end = row_end;
    if (is_empty) {
        end = start;
        flags |= BK_ROW_ENDS;
    } else if (range.end <= own->end) {
        const uint32_t at = range.end - own->start;
        const uint32_t joined = bk_line_rows_join(&own->rows, at, BK_AFFINITY_LEFT);
        if (joined < row->joined) return false;
        if (joined == row->joined && row->row_in_line > 0) return false;
        if (joined <= row_end) flags |= BK_ROW_ENDS;
        if (joined < row_end) end = joined;
    } else if (range.end <= line_end_seen(projection, row)) {
        // What is hidden after the line ends with it.
        flags |= BK_ROW_ENDS;
    }
    if (end < start) end = start;
    found->range = (bk_row_range){.start = start - row->joined, .end = end - row->joined};
    found->row_flags = flags;
    BK_ASSERT(found->range.end <= row->bytes);
    return true;
}

// The same for the ones that take whole lines: from the first row of a line to the last one.
static bool whole_range_of(const bk_projection *projection, const bk_view_row *row,
    bk_mark_range range, bk_row_decoration *found) {
    const bk_projection_line *own = &projection->line;
    BK_ASSERT(range.start <= range.end);
    BK_ASSERT(own->line == row->line);
    if (range.start > own->end || range.end < own->start) return false;
    const bool has_start = row->row_in_line == 0 && range.start >= line_start_seen(projection, row);
    // It takes the line up to its end, also if not all of it is seen.
    bk_view_row whole = *row;
    whole.is_last = row->is_last || row->is_cut_last;
    const bool has_end = whole.is_last && range.end <= line_end_seen(projection, &whole);
    found->range = (bk_row_range){.start = 0, .end = row->bytes};
    found->row_flags = (has_start ? BK_ROW_STARTS : 0U) | (has_end ? BK_ROW_ENDS : 0U);
    return true;
}

static bool found_is_after(const void *context, uint32_t a, uint32_t b) {
    const bk_row_decoration *found = context;
    const bk_row_decoration *left = &found[a];
    const bk_row_decoration *right = &found[b];
    BK_ASSERT(left->range.start <= left->range.end);
    BK_ASSERT(right->range.start <= right->range.end);
    if (left->decoration.order != right->decoration.order) {
        return left->decoration.order > right->decoration.order;
    }
    // The rest is only so that it is always the same.
    if (left->decoration.look != right->decoration.look) {
        return left->decoration.look > right->decoration.look;
    }
    if (left->range.start != right->range.start) return left->range.start > right->range.start;
    if (left->range.end != right->range.end) return left->range.end > right->range.end;
    if (left->decoration.owner != right->decoration.owner) {
        return left->decoration.owner > right->decoration.owner;
    }
    if (left->decoration.paint != right->decoration.paint) {
        return left->decoration.paint > right->decoration.paint;
    }
    return left->decoration.lane > right->decoration.lane;
}

static void found_swap(void *context, uint32_t a, uint32_t b) {
    bk_row_decoration *found = context;
    BK_ASSERT(a != b);
    BK_ASSERT(found[a].range.start <= found[a].range.end);
    const bk_row_decoration kept = found[a];
    found[a] = found[b];
    found[b] = kept;
}

// The bytes of the text that the row has. A hint at one of its ends has the one where it is.
static bk_mark_range row_text_range(const bk_projection *projection, const bk_view_row *row) {
    const bk_projection_line *own = &projection->line;
    const uint32_t first = bk_line_rows_split(&own->rows, row->joined);
    const uint32_t last = bk_line_rows_split(&own->rows, row->joined + row->bytes);
    BK_ASSERT(first <= last);
    BK_ASSERT(last <= own->end - own->start);
    return (bk_mark_range){.start = own->start + first, .end = own->start + last};
}

// Whether nobody sees it if what is before a byte of the row is not on the screen. What goes before
// or after its letters takes room, and the margin is always there.
static bool found_is_before(const bk_row_decoration *found, uint32_t from) {
    const uint32_t paint_letters = BK_PAINT_TEXT | BK_PAINT_BACK | BK_PAINT_RULER |
                                   BK_PAINT_MINIMAP;
    BK_ASSERT(found->range.start <= found->range.end);
    BK_ASSERT((found->decoration.paint & ~BK_PAINT_ALL) == 0);
    if (found->range.end >= from) return false;
    if ((found->decoration.flags & BK_DECORATION_WHOLE_LINE) != 0) return false;
    return (found->decoration.paint & ~paint_letters) == 0;
}

uint32_t bk_row_decorations_find(const bk_projection *projection, const bk_view_row *row,
    const bk_layers *layers, uint32_t from, bk_row_decoration *found, uint32_t found_max) {
    const bk_projection_line *own = &projection->line;
    BK_ASSERT(own->is_valid);
    BK_ASSERT(own->line == row->line);
    // One that takes whole lines may only touch another row of this one.
    const bool is_part = row->row_in_line > 0 || !row->is_last;
    const bk_mark_range range = row_text_range(projection, row);
    const bk_mark_range line = {.start = own->start, .end = own->end};
    bk_layers_walk walk = bk_layers_search(range, is_part ? line : range, layers->filter.paint);
    bk_layers_found each;
    uint32_t count = 0;
    while (bk_layers_next(layers, &walk, &each)) {
        bk_row_decoration one = {.decoration = each.decoration};
        const bool is_whole = (each.decoration.flags & BK_DECORATION_WHOLE_LINE) != 0;
        const bool is_here = is_whole ? whole_range_of(projection, row, each.range, &one)
                                      : bk_row_range_of(projection, row, each.range, &one);
        if (!is_here || found_is_before(&one, from)) continue;
        if (count < found_max) found[count] = one;
        count += 1;
    }
    const bk_sort_by by = {.is_after = found_is_after, .swap = found_swap, .context = found};
    bk_sort(&by, count < found_max ? count : found_max);
    return count;
}

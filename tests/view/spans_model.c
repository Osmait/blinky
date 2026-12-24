#include "view/spans_model.h"

#include "base/arena.h"
#include "base/tree_nodes.h"
#include "test.h"
#include "view/spans.h"
#include "view/spans_check.h"

#include <stdalign.h>
#include <stdbool.h>
#include <stdint.h>
#include <string.h>

#define MODEL_LINES_MAX 3000U
#define MODEL_ALONE_MAX 20U // Hidden ranges and lines with extras: what the spans have to keep.
#define MODEL_SPANS_MAX 48U // Few, so that they are joined often.
#define MODEL_MEMORY_BYTES (1U << 20U)
#define MODEL_NODES_FREE 111U // With this and nothing else, it has to make room all the time.
#define ROW_HEIGHT 20U

typedef struct model_line {
    uint32_t rows; // The last ones that were measured.
    bk_span_extra extra;
    uint32_t hidden_by; // Who hides it.
    bool is_known;      // Nothing changed since then, so the spans have to know it too.
} model_line;

typedef struct model {
    bk_spans spans;
    uint32_t count;
    uint32_t sweeps; // Of the spans, when it was looked at.
} model;

typedef struct source {
    const uint8_t *bytes;
    uint32_t count;
    uint32_t at;
} source;

static alignas(BK_ARENA_ALIGNMENT_BYTES_MAX) uint8_t memory_of_spans[MODEL_MEMORY_BYTES];
static model_line lines[MODEL_LINES_MAX];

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

static bool line_has_extra(const model_line *line) {
    return line->extra.rows > 0 || line->extra.height > 0;
}

// How many hidden ranges and lines with extras there would be.
static uint32_t model_alone(const model *self) {
    uint32_t alone = 0;
    for (uint32_t index = 0; index < self->count; index += 1) {
        const uint32_t before = index > 0 ? lines[index - 1U].hidden_by : 0;
        if (lines[index].hidden_by > 0 && lines[index].hidden_by != before) alone += 1;
        if (line_has_extra(&lines[index])) alone += 1;
    }
    return alone;
}

static void span_check(const bk_span *span, uint32_t line, bool forgets) {
    uint32_t rows = 0;
    bool are_known = true;
    for (uint32_t index = line; index < line + span->lines; index += 1) {
        const model_line *own = &lines[index];
        TEST_CHECK((own->hidden_by > 0) == (span->kind == BK_SPAN_HIDDEN));
        TEST_CHECK(own->hidden_by == span->hidden_by);
        TEST_CHECK(own->extra.height == (span->lines == 1 ? span->extra.height : 0));
        if (own->is_known) TEST_CHECK(own->extra.rows == span->extra.rows);
        if (span->kind == BK_SPAN_EVEN) TEST_CHECK(own->rows == span->rows / span->lines);
        rows += own->rows;
        are_known = are_known && own->is_known;
    }
    if (span->kind == BK_SPAN_HIDDEN) {
        TEST_CHECK(span->rows == 0);
        return;
    }
    TEST_CHECK(span->rows >= span->lines);
    if (span->kind != BK_SPAN_GUESS) TEST_CHECK(are_known && span->rows == rows);
    if (span->kind != BK_SPAN_GUESS) return;
    for (uint32_t index = line; index < line + span->lines; index += 1) {
        TEST_CHECK(forgets || !lines[index].is_known);
        lines[index].is_known = false;
    }
}

static void near_check(const model *self, uint32_t line, bk_spans_near *near) {
    const bk_span span = bk_spans_at_line(&self->spans, line);
    const bk_span other = bk_spans_near_line(&self->spans, line, near);
    TEST_CHECK(other.line == span.line);
    TEST_CHECK(other.lines == span.lines);
    TEST_CHECK(other.row == span.row);
    TEST_CHECK(other.rows == span.rows);
    TEST_CHECK(other.kind == span.kind);
    TEST_CHECK(other.hidden_by == span.hidden_by);
    TEST_CHECK(other.extra.rows == span.extra.rows);
    TEST_CHECK(other.extra.height == span.extra.height);
    TEST_CHECK(other.extra_before.rows == span.extra_before.rows);
    TEST_CHECK(other.extra_before.height == span.extra_before.height);
}

// Down, up, and in jumps, from a line that is another one after each change.
static void model_near(const model *self) {
    bk_spans_near near = {.line_end = 0};
    TEST_CHECK(self->count > 0);
    const uint32_t first = bk_spans_rows(&self->spans) * 31U % self->count;
    const uint32_t end = self->count - first < 32U ? self->count : first + 32U;
    for (uint32_t line = first; line < end; line += 1) near_check(self, line, &near);
    for (uint32_t line = end; line > first; line -= 1) near_check(self, line - 1U, &near);
    for (uint32_t at = 0; at < 16; at += 1) near_check(self, at * 7919U % self->count, &near);
}

static void model_check(model *self) {
    spans_check(&self->spans);
    // To make room, it may forget lines that nobody touched.
    const bool forgets = self->sweeps != self->spans.sweep_count;
    self->sweeps = self->spans.sweep_count;
    bk_span before = {.line = 0};
    uint32_t line = 0;
    while (line < self->count) {
        const bk_span span = bk_spans_at_line(&self->spans, line);
        TEST_CHECK(span.line == line);
        TEST_CHECK(span.row == before.rows);
        TEST_CHECK(span.extra_before.rows == before.extra.rows);
        TEST_CHECK(span.extra_before.height == before.extra.height);
        TEST_CHECK(span.lines <= self->count - line);
        span_check(&span, line, forgets);
        before.rows += span.rows;
        before.extra.rows += span.extra.rows;
        before.extra.height += span.extra.height;
        line += span.lines;
    }
    model_near(self);
    const bk_span total = bk_spans_total(&self->spans);
    TEST_CHECK(total.lines == self->count);
    TEST_CHECK(total.rows == before.rows);
    TEST_CHECK(bk_spans_rows(&self->spans) == before.rows);
    TEST_CHECK(total.extra.rows == before.extra.rows);
    TEST_CHECK(total.extra.height == before.extra.height);
}

static uint64_t span_top(const bk_span *span) {
    return bk_spans_height(span->row, span->extra_before, ROW_HEIGHT);
}

static void model_find(const model *self, source *from) {
    const bk_span total = bk_spans_total(&self->spans);
    if (total.rows > 0) {
        const uint32_t row = source_take(from, 65536) % total.rows;
        const bk_span span = bk_spans_at_row(&self->spans, row);
        TEST_CHECK(span.row <= row);
        TEST_CHECK(row - span.row < span.rows);
        TEST_CHECK(bk_spans_at_line(&self->spans, span.line).row == span.row);
    }
    const uint64_t height_total = bk_spans_height(total.rows, total.extra, ROW_HEIGHT);
    if (height_total == 0) return;
    const uint32_t wanted = source_take(from, 65536) * 7U;
    const uint64_t height = wanted < height_total ? wanted : height_total - 1U;
    const bk_span span = bk_spans_at_height(&self->spans, height, ROW_HEIGHT);
    const uint64_t top = span_top(&span);
    TEST_CHECK(top <= height);
    TEST_CHECK(height - top < bk_spans_height(span.rows, span.extra, ROW_HEIGHT));
    TEST_CHECK(bk_spans_at_line(&self->spans, span.line).lines == span.lines);
}

// The lines of the spans where a change starts and ends are not known any more, unless each one
// had the same rows.
static void model_forget(const model *self, uint32_t line, uint32_t count) {
    const uint32_t ends[] = {line, line + count - 1U};
    for (uint32_t end = 0; end < 2; end += 1) {
        const bk_span span = bk_spans_at_line(&self->spans, ends[end]);
        if (span.kind != BK_SPAN_TOTAL) continue;
        for (uint32_t index = span.line; index < span.line + span.lines; index += 1) {
            lines[index].is_known = false;
        }
    }
}

static void model_measure(model *self, source *from) {
    const uint32_t line = source_take(from, self->count);
    const bk_span span = bk_spans_at_line(&self->spans, line);
    if (span.kind == BK_SPAN_HIDDEN) return;
    const uint32_t left = span.line + span.lines - line;
    const uint32_t wanted = 1U + source_take(from, 40);
    const uint32_t each = 1U + (source_take(from, 6) % 4U);
    const bool is_even = source_take(from, 2) == 0;
    bk_spans_measure measure = {
        .line = line, .lines = wanted < left ? wanted : left, .is_even = true};
    model_forget(self, line, measure.lines);
    for (uint32_t index = 0; index < measure.lines; index += 1) {
        const uint32_t rows = is_even || index % 3U == 0 ? each : 1U;
        measure.is_even = measure.is_even && rows == (index == 0 ? rows : lines[line].rows);
        // The ones with a height of their own are never more than the rows.
        lines[line + index].rows = rows > span.extra.rows ? rows : span.extra.rows;
        measure.rows += lines[line + index].rows;
        lines[line + index].is_known = true;
    }
    bk_spans_measured(&self->spans, &measure);
}

static void model_hide(model *self, source *from) {
    const uint32_t line = source_take(from, self->count);
    const uint32_t wanted = 1U + source_take(from, 300);
    const uint32_t count = wanted < self->count - line ? wanted : self->count - line;
    const bool is_hidden = source_take(from, 3) == 0;
    const uint32_t by = 1U + source_take(from, BK_HIDDEN_BY_ALL);
    const uint32_t more = is_hidden ? bk_spans_hide_more(&self->spans, line, count, by)
                                    : bk_spans_show_more(&self->spans, line, count, by);
    const uint32_t alone = self->spans.alone_count;
    if (model_alone(self) + more > MODEL_ALONE_MAX) return;
    if (is_hidden) model_forget(self, line, count);
    for (uint32_t index = line; index < line + count; index += 1) {
        const uint32_t before = lines[index].hidden_by;
        if (!is_hidden && (before & by) == 0) continue;
        const uint32_t after = is_hidden ? before | by : before & ~by;
        lines[index] = (model_line){.rows = after > 0 ? 0U : 1U, .hidden_by = after};
    }
    if (is_hidden) {
        bk_spans_hide(&self->spans, line, count, by);
    } else {
        bk_spans_show(&self->spans, line, count, by);
    }
    TEST_CHECK(self->spans.alone_count <= alone + more);
}

static void model_extra(model *self, source *from) {
    const uint32_t line = source_take(from, self->count);
    model_line *own = &lines[line];
    const bool has_extra = source_take(from, 2) == 0;
    if (has_extra && model_alone(self) + 1U > MODEL_ALONE_MAX) return;
    const bk_span span = bk_spans_at_line(&self->spans, line);
    if (span.kind == BK_SPAN_TOTAL && span.lines > 1) model_forget(self, line, 1);
    own->extra = (bk_span_extra){0};
    if (has_extra) {
        own->extra.height = 1U + source_take(from, 500);
        own->extra.rows = own->hidden_by > 0 ? 0U : source_take(from, 2);
    }
    bk_spans_extra_set(&self->spans, line, own->extra);
}

static void model_change(model *self, source *from) {
    const uint32_t line = source_take(from, self->count);
    const uint32_t kind = source_take(from, 8);
    const uint32_t removed_max = self->count - line - 1U;
    uint32_t removed = source_take(from, kind == 0 ? 400 : 3);
    uint32_t added = source_take(from, kind == 1 ? 400 : 3);
    if (removed > removed_max) removed = removed_max;
    if (added > MODEL_LINES_MAX - self->count) added = MODEL_LINES_MAX - self->count;
    model_forget(self, line, removed + 1U);
    const uint32_t after = line + 1U + removed;
    memmove(&lines[line + 1U + added], &lines[after], (self->count - after) * sizeof(lines[0]));
    lines[line].is_known = false;
    for (uint32_t index = line + 1U; index <= line + added; index += 1) {
        const uint32_t by = lines[line].hidden_by;
        lines[index] = (model_line){.rows = by > 0 ? 0U : 1U, .hidden_by = by};
    }
    self->count = self->count - removed + added;
    bk_spans_lines_change(&self->spans, line, removed, added);
}

// The rows of all of them stay, and only the ones of the range are a guess, or of a span whose
// lines do not have a number of their own.
static void model_guess(model *self, source *from) {
    const uint32_t line = source_take(from, self->count);
    const uint32_t wanted = 1U + source_take(from, source_take(from, 4) == 0 ? 400 : 8);
    const uint32_t count = wanted < self->count - line ? wanted : self->count - line;
    const uint32_t rows = bk_spans_rows(&self->spans);
    const bk_span before = bk_spans_at_line(&self->spans, line);
    model_forget(self, line, count);
    for (uint32_t index = line; index < line + count; index += 1) lines[index].is_known = false;
    bk_spans_lines_guess(&self->spans, line, count);
    TEST_CHECK(bk_spans_rows(&self->spans) == rows);
    // The ones before do not move either.
    if (before.line == line) TEST_CHECK(bk_spans_at_line(&self->spans, line).row <= before.row);
    for (uint32_t index = line; index < line + count; index += 1) {
        const bk_span span = bk_spans_at_line(&self->spans, index);
        TEST_CHECK(span.kind == BK_SPAN_HIDDEN || span.kind == BK_SPAN_GUESS);
    }
}

static void model_step(model *self, source *from) {
    const uint32_t action = source_take(from, 32);
    if (action < 14) {
        model_measure(self, from);
    } else if (action < 18) {
        model_hide(self, from);
    } else if (action < 21) {
        model_extra(self, from);
    } else if (action < 27) {
        model_change(self, from);
    } else if (action < 28) {
        model_guess(self, from);
    } else if (action < 30) {
        model_find(self, from);
    } else if (action == 30) {
        const uint32_t line = source_take(from, self->count);
        bk_spans_keep(&self->spans, line, 60);
    } else if (source_take(from, 4) == 0) {
        const uint32_t line = source_take(from, self->count);
        const uint32_t count = 1U + source_take(from, self->count - line);
        // The ones that share a span with them may be forgotten too.
        const bk_span first = bk_spans_at_line(&self->spans, line);
        const bk_span last = bk_spans_at_line(&self->spans, line + count - 1U);
        for (uint32_t index = first.line; index < last.line + last.lines; index += 1) {
            lines[index].is_known = false;
        }
        bk_spans_lines_stale(&self->spans, line, count);
        for (uint32_t index = line; index < line + count; index += 1) {
            const bk_span span = bk_spans_at_line(&self->spans, index);
            TEST_CHECK(span.kind == BK_SPAN_HIDDEN || span.kind == BK_SPAN_GUESS);
        }
    } else if (source_take(from, 6) == 0) {
        for (uint32_t index = 0; index < self->count; index += 1) lines[index].is_known = false;
        bk_spans_stale(&self->spans);
    }
}

uint32_t spans_model_run(const uint8_t *actions, uint32_t action_bytes) {
    source from = {.bytes = actions, .count = action_bytes};
    bk_arena arena = bk_arena_open(memory_of_spans, sizeof(memory_of_spans));
    model self = {.spans = bk_spans_create(&arena, MODEL_SPANS_MAX),
        .count = 1U + source_take(&from, MODEL_LINES_MAX)};
    bk_spans_open(&self.spans, self.count);
    while (self.spans.nodes.count_free > MODEL_NODES_FREE) {
        (void)bk_tree_node_take(&self.spans.nodes, 0);
    }
    for (uint32_t index = 0; index < self.count; index += 1) lines[index] = (model_line){.rows = 1};
    while (from.at < from.count) {
        model_step(&self, &from);
        model_check(&self);
    }
    return self.spans.sweep_count;
}

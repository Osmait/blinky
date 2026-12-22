#include "view/projection_model.h"

#include "base/arena.h"
#include "base/result.h"
#include "base/tree_nodes.h"
#include "base/units.h"
#include "test.h"
#include "text/app.h"
#include "text/blocks.h"
#include "text/document.h"
#include "text/marks.h"
#include "text/positions.h"
#include "text/reader.h"
#include "view/hints.h"
#include "view/line_rows.h"
#include "view/line_walk.h"
#include "view/projection.h"
#include "view/spans.h"
#include "view/wrapping.h"

#include <stdalign.h>
#include <stdbool.h>
#include <stdint.h>
#include <string.h>

#define MODEL_TEXT_MAX 3000U
#define MODEL_LINES_MAX 256U
#define MODEL_ROWS_MAX 8192U
#define MODEL_HINTS_MAX 12U
#define MODEL_MEMORY_BYTES (1U << 20U)
#define NARROW 16U

typedef struct source {
    const uint8_t *bytes;
    uint32_t count;
    uint32_t at;
} source;

typedef struct model {
    app_memory memory;
    bk_document *document;
    bk_projection projection;
    bk_line_rules rules;
    uint32_t bytes;
    uint32_t lines;
    bool is_hidden[MODEL_LINES_MAX];
    uint32_t first_row[MODEL_LINES_MAX + 1U];
    bk_mark hints[MODEL_HINTS_MAX];
    uint32_t hints_count;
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

// A byte that is not inside of a letter.
static uint32_t letter_take(const model *self, source *from) {
    const bk_reader reader = bk_document_reader(self->document);
    uint32_t byte = source_take(from, self->bytes + 1U);
    while (!bk_reader_is_place(&reader, byte)) byte -= 1;
    return byte;
}

static model_line line_read(model *self, uint32_t line) {
    const bk_reader reader = bk_document_reader(self->document);
    const bk_line_source from = bk_line_source_open(
        &self->rules, &reader, &self->projection.hints, (bk_line){line});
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

// The first row of each line, and at the end how many there are.
static void rows_count(model *self) {
    uint32_t rows = 0;
    for (uint32_t line = 0; line < self->lines; line += 1) {
        self->first_row[line] = rows;
        if (!self->is_hidden[line]) rows += line_read(self, line).rows.rows_count;
    }
    self->first_row[self->lines] = rows;
}

static uint32_t seen_count(const model *self) {
    uint32_t count = 0;
    for (uint32_t line = 0; line < self->lines; line += 1) count += self->is_hidden[line] ? 0 : 1;
    return count;
}

// If everything is measured, the numbers of the rows are the ones of the model too.
static void place_check(model *self, source *from, bool is_measured) {
    const bk_reader reader = bk_document_reader(self->document);
    const uint32_t byte = letter_take(self, from);
    const bk_affinity affinity = affinity_take(from);
    const uint32_t line = bk_reader_place(&reader, (bk_byte){byte}).of[BK_SUM_BREAKS];
    const bk_view_place place = bk_projection_place_of(
        &self->projection, (bk_byte){byte}, affinity);
    uint32_t seen = line;
    while (seen > 0 && self->is_hidden[seen]) seen -= 1;
    if (self->is_hidden[seen]) {
        TEST_CHECK(place.row == 0 && place.at == 0);
        return;
    }
    const uint32_t first = is_measured ? self->first_row[seen] : 0;
    const model_line own = line_read(self, seen);
    // Inside of a line break, it is the end of its line.
    uint32_t at = own.end;
    if (seen == line && byte < own.end) at = byte;
    const bk_row_place expected = bk_line_rows_place(&own.rows, at - own.start, affinity);
    TEST_CHECK(place.at == expected.at);
    if (is_measured) TEST_CHECK(place.row == first + expected.row);
    // What it answers is a row that is there, also if there are guesses before it.
    const bk_view_row row = bk_projection_row(&self->projection, place.row);
    TEST_CHECK(row.row == place.row);
    TEST_CHECK(row.line == seen);
    TEST_CHECK(row.row_in_line == expected.row);
}

static void row_check(model *self, source *from, bool is_measured) {
    const uint32_t rows = bk_projection_rows(&self->projection);
    const uint32_t asked = source_take(from, rows);
    const bk_view_row row = bk_projection_row(&self->projection, asked);
    TEST_CHECK(!self->is_hidden[row.line]);
    if (is_measured) {
        TEST_CHECK(rows == self->first_row[self->lines]);
        TEST_CHECK(row.row == asked);
        TEST_CHECK(row.row == self->first_row[row.line] + row.row_in_line);
    }
    const model_line own = line_read(self, row.line);
    TEST_CHECK(row.row_in_line < own.rows.rows_count);
    TEST_CHECK(row.is_last == (row.row_in_line + 1U == own.rows.rows_count));
    TEST_CHECK(row.start_width == (row.row_in_line > 0 ? own.start_width : 0));
    TEST_CHECK(row.bytes == bk_line_rows_bytes(&own.rows, row.row_in_line));

    const uint32_t at = source_take(from, row.bytes + 3U);
    const bk_row_place inside = {.row = row.row_in_line, .at = at < row.bytes ? at : row.bytes};
    const bk_view_place place = {.row = row.row, .at = at};
    const bk_byte byte = bk_projection_text_at(&self->projection, place);
    TEST_CHECK(byte.at == own.start + bk_line_rows_text_at(&own.rows, inside));
    const bk_affinity affinity = affinity_take(from);
    const bk_view_place stop = bk_projection_stop(&self->projection, place, affinity);
    const bk_row_place expected = bk_line_rows_stop(&own.rows, inside, affinity);
    TEST_CHECK(stop.row == row.row - row.row_in_line + expected.row);
    TEST_CHECK(stop.at == expected.at);
}

static void model_check(model *self, source *from) {
    const bk_spans *spans = &self->projection.spans;
    TEST_CHECK(bk_spans_total(spans).lines == self->lines);
    bk_spans_check(spans);
    for (uint32_t line = 0; line < self->lines; line += 1) {
        const bool is_seen = bk_projection_is_seen(&self->projection, (bk_line){line});
        TEST_CHECK(is_seen == !self->is_hidden[line]);
    }
    const uint32_t steps = source_take(from, 4);
    bool is_measured = false;
    for (uint32_t step = 0; step < steps && !is_measured; step += 1) {
        is_measured = !bk_projection_step(&self->projection);
    }
    // One of each two times, all of it.
    if (source_take(from, 2) == 0) {
        uint32_t turns = 0;
        while (bk_projection_step(&self->projection)) turns += 1;
        TEST_CHECK(turns <= self->lines);
        is_measured = true;
    }
    if (is_measured) rows_count(self);
    for (uint32_t turn = 0; turn < 3; turn += 1) {
        place_check(self, from, is_measured);
        row_check(self, from, is_measured);
    }
}

static void text_change(model *self, source *from) {
    static const char *const words[] = {"", "a", "word and ", "\n", "one\ntwo\n\n", "\t  if (x) ",
        "\xE4\xBD\xA0\xE5\xA5\xBD", "\r\n", "long_name_that_is_cut_somewhere_in_the_middle",
        "\n    a\n    b\n"};
    static char text[1024];
    const uint32_t kind = source_take(from, 14);
    const char *word = kind < 10 ? words[kind] : text;
    if (kind >= 10) {
        // More rows than the ones that are looked at together.
        memset(text, kind == 13 ? ' ' : 'x', sizeof(text) - 1U);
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
    const uint32_t first = bk_reader_place(&before, (bk_byte){start}).of[BK_SUM_BREAKS];
    const uint32_t last = bk_reader_place(&before, (bk_byte){end}).of[BK_SUM_BREAKS];
    app_edit(self->document, start, end, word);
    const bk_reader after = bk_document_reader(self->document);
    const uint32_t lines = bk_line_count(&after);
    const uint32_t kept = self->lines - last - 1U;
    memmove(&self->is_hidden[lines - kept], &self->is_hidden[last + 1U], kept);
    // The new lines are as the one that they come from.
    for (uint32_t line = first + 1U; line < lines - kept; line += 1) {
        self->is_hidden[line] = self->is_hidden[first];
    }
    self->lines = lines;
    self->bytes = bk_reader_end(&after).of[BK_SUM_BYTES];
    if (seen_count(self) == 0) memset(self->is_hidden, 0, sizeof(self->is_hidden));
}

static void lines_hide(model *self, source *from, bool is_hidden) {
    const uint32_t line = source_take(from, self->lines);
    uint32_t count = source_take(from, 9);
    if (count > self->lines - line) count = self->lines - line;
    if (!is_hidden) {
        bk_projection_show(&self->projection, (bk_line){line}, count);
        memset(&self->is_hidden[line], 0, count);
        return;
    }
    bool before[MODEL_LINES_MAX];
    memcpy(before, self->is_hidden, sizeof(before));
    memset(&self->is_hidden[line], 1, count);
    const bool is_allowed = seen_count(self) > 0;
    const bk_result result = bk_projection_hide(&self->projection, (bk_line){line}, count);
    TEST_CHECK(result == (is_allowed ? BK_OK : BK_INVALID));
    if (!is_allowed) memcpy(self->is_hidden, before, sizeof(before));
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

static void rules_change(model *self, source *from) {
    self->rules.row_width = (uint64_t)source_take(from, 30) * NARROW;
    const uint32_t indent = source_take(from, BK_WRAPPING_INDENT_DEEP + 1U);
    self->rules.indent = (bk_wrapping_indent)indent;
    self->rules.is_keeping_words = source_take(from, 2) == 0;
    bk_projection_rules_set(&self->projection, &self->rules);
}

void projection_model_run(const uint8_t *actions, uint32_t action_bytes) {
    static model self;
    self = (model){.lines = 1,
        .rules = {
            .widths = {.narrow = NARROW, .wide = 2U * NARROW, .control = NARROW, .tab_size = 4}}};
    source from = {.bytes = actions, .count = action_bytes};
    TEST_CHECK(bk_wrapping_letters_set(&self.rules.letters, (const uint8_t *)"([{", 3,
                   (const uint8_t *)" \t})];,", 7) == BK_OK);
    self.document = app_document(&self.memory, "", 65536);
    bk_arena arena = bk_arena_open(memory_of_projection, sizeof(memory_of_projection));
    const bk_projection_limits limits = {
        .spans_max = 600, .hints_max = MODEL_HINTS_MAX, .hint_text_max = 1024};
    self.projection = bk_projection_create(&arena, &limits);
    TEST_CHECK(bk_projection_attach(&self.projection, self.document, &self.rules) == BK_OK);
    while (from.at < action_bytes) {
        const uint32_t action = source_take(&from, 10);
        if (action < 5) {
            text_change(&self, &from);
        } else if (action == 5) {
            lines_hide(&self, &from, true);
        } else if (action == 6) {
            lines_hide(&self, &from, false);
        } else if (action < 9) {
            hint_change(&self, &from);
        } else {
            rules_change(&self, &from);
        }
        model_check(&self, &from);
    }
    bk_projection_detach(&self.projection);
    TEST_CHECK(bk_document_destroy(self.document) == BK_OK);
}

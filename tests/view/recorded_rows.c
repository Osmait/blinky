#include "view/recorded_rows.h"

#include "base/arena.h"
#include "base/result.h"
#include "base/units.h"
#include "json.h"
#include "test.h"
#include "text/app.h"
#include "text/document.h"
#include "text/marks.h"
#include "view/decorations.h"
#include "view/hints.h"
#include "view/line_walk.h"
#include "view/projection.h"
#include "view/spans.h"
#include "view/wrapping.h"

#include <stdalign.h>
#include <stdbool.h>
#include <stdint.h>
#include <stdio.h>
#include <string.h>

#define LINE_MAX (1U << 16U)
#define NODES_MAX (1U << 14U)
#define TEXT_MAX 4096U

static char line[LINE_MAX];
static json_node nodes[NODES_MAX];
static bk_line_rules rules;
static alignas(BK_ARENA_ALIGNMENT_BYTES_MAX) uint8_t memory_of_rows[1U << 20U];

static bool line_read(recorded_rows *self) {
    if (fgets(line, sizeof(line), self->file) == NULL) return false;
    const size_t bytes = strlen(line);
    TEST_CHECK(bytes > 0 && line[bytes - 1U] == '\n');
    self->record = (json){
        .text = line, .text_bytes = (uint32_t)bytes, .nodes = nodes, .nodes_max = NODES_MAX};
    TEST_CHECK(json_parse(&self->record));
    return true;
}

uint32_t recorded_member(const recorded_rows *self, uint32_t object, const char *key) {
    const uint32_t node = json_member(&self->record, object, key);
    TEST_CHECK(node != JSON_NONE);
    return node;
}

uint32_t recorded_number(const recorded_rows *self, uint32_t list, uint32_t at) {
    int64_t value = 0;
    TEST_CHECK(json_integer(&self->record, json_item(&self->record, list, at), &value));
    TEST_CHECK(value >= 0 && value < UINT32_MAX);
    return (uint32_t)value;
}

static uint32_t member_number(const recorded_rows *self, const char *key) {
    int64_t value = 0;
    TEST_CHECK(json_integer(&self->record, recorded_member(self, 0, key), &value));
    TEST_CHECK(value >= 0 && value < UINT32_MAX);
    return (uint32_t)value;
}

void recorded_open(recorded_rows *self) {
    static char before[TEXT_MAX];
    static char after[TEXT_MAX];
    *self = (recorded_rows){.file = fopen(TEST_PARITY_FOLDER "/recorded/frames.jsonl", "rb")};
    TEST_CHECK(self->file != NULL);
    TEST_CHECK(line_read(self));
    const uint32_t before_bytes = json_text(
        &self->record, recorded_member(self, 0, "before"), before, sizeof(before));
    const uint32_t after_bytes = json_text(
        &self->record, recorded_member(self, 0, "after"), after, sizeof(after));
    TEST_CHECK(before_bytes <= TEXT_MAX && after_bytes <= TEXT_MAX);
    rules = (bk_line_rules){.widths = {.narrow = RECORDED_NARROW,
                                .wide = 2U * RECORDED_NARROW,
                                .control = RECORDED_NARROW,
                                .tab_size = 4}};
    TEST_CHECK(bk_wrapping_letters_set(&rules.letters, (const uint8_t *)before, before_bytes,
                   (const uint8_t *)after, after_bytes) == BK_OK);
}

static void view_close(recorded_rows *self) {
    if (self->document == NULL) return;
    bk_decorations_detach(&self->decorations, self->document);
    bk_projection_detach(&self->projection);
    TEST_CHECK(bk_document_destroy(self->document) == BK_OK);
    self->document = NULL;
}

static void hints_read(recorded_rows *self) {
    static char text[TEXT_MAX];
    const uint32_t list = recorded_member(self, 0, "hints");
    for (uint32_t index = 0; json_item(&self->record, list, index) != JSON_NONE; index += 1) {
        const uint32_t item = json_item(&self->record, list, index);
        const uint32_t at = recorded_number(self, item, 0);
        const bk_hint_options options = {
            .mark = {.range = {.start = at, .end = at}, .value = self->decorations_count + index},
            .is_after = recorded_number(self, item, 1) != 0,
            .text = (const uint8_t *)text,
            .text_bytes = json_text(
                &self->record, json_item(&self->record, item, 2), text, sizeof(text)),
            .width = recorded_number(self, item, 3) * RECORDED_NARROW,
        };
        bk_mark added;
        TEST_CHECK(bk_projection_hint_add(&self->projection, &options, &added) == BK_OK);
    }
}

static void decorations_read(recorded_rows *self) {
    const uint32_t list = recorded_member(self, 0, "decorations");
    self->decorations_count = 0;
    for (uint32_t index = 0; json_item(&self->record, list, index) != JSON_NONE; index += 1) {
        const uint32_t item = json_item(&self->record, list, index);
        const uint32_t kind = recorded_number(self, item, 2);
        uint32_t paint = 0;
        if ((kind & RECORDED_LETTERS) != 0) paint |= BK_PAINT_TEXT;
        if ((kind & RECORDED_BEFORE) != 0) paint |= BK_PAINT_BEFORE;
        if ((kind & RECORDED_AFTER) != 0) paint |= BK_PAINT_AFTER;
        // The view of Monaco has them all, also the ones that paint nothing.
        const bk_decoration_options options = {.range = {.start = recorded_number(self, item, 0),
                                                   .end = recorded_number(self, item, 1)},
            .decoration = {.look = index,
                .paint = (uint16_t)(paint | BK_PAINT_BACK),
                .flags = (kind & RECORDED_WHOLE) != 0 ? BK_DECORATION_WHOLE_LINE : 0U}};
        bk_mark added;
        TEST_CHECK(bk_decorations_add(&self->decorations, &options, &added) == BK_OK);
        self->decorations_count += 1;
    }
}

bool recorded_next(recorded_rows *self) {
    static char text[TEXT_MAX];
    view_close(self);
    if (!line_read(self)) {
        TEST_CHECK(fclose(self->file) == 0);
        return false;
    }
    const uint32_t bytes = json_text(
        &self->record, recorded_member(self, 0, "text"), text, sizeof(text));
    TEST_CHECK(bytes < TEXT_MAX);
    text[bytes] = '\0';
    self->bytes = bytes;
    self->memory = (app_memory){.allocations = 0};
    self->document = app_document(&self->memory, text, 1U << 16U);
    bk_arena arena = bk_arena_open(memory_of_rows, sizeof(memory_of_rows));
    const bk_projection_limits limits = {
        .spans_max = 256, .zones_max = 4, .tall_max = 4, .hints_max = 8, .hint_text_max = 512};
    self->projection = bk_projection_create(&arena, &limits);
    self->decorations = bk_decorations_create(&arena, RECORDED_DECORATIONS_MAX);
    rules.row_width = (uint64_t)member_number(self, "column") * RECORDED_NARROW;
    const uint32_t indent = member_number(self, "indent");
    TEST_CHECK(indent <= BK_WRAPPING_INDENT_DEEP);
    rules.indent = (bk_wrapping_indent)indent;
    TEST_CHECK(bk_projection_attach(&self->projection, self->document, &rules) == BK_OK);
    TEST_CHECK(bk_decorations_attach(&self->decorations, self->document) == BK_OK);
    decorations_read(self);
    hints_read(self);
    const uint32_t hidden = recorded_member(self, 0, "hidden");
    for (uint32_t index = 0; json_item(&self->record, hidden, index) != JSON_NONE; index += 1) {
        const uint32_t item = json_item(&self->record, hidden, index);
        const bk_line first = {recorded_number(self, item, 0)};
        const uint32_t count = recorded_number(self, item, 1);
        TEST_CHECK(bk_projection_hide(&self->projection, first, count, BK_HIDDEN_BY_APP) == BK_OK);
    }
    while (bk_projection_step(&self->projection)) {
    }
    return true;
}

#include "view/line_walk.h"

#include "base/arena.h"
#include "base/result.h"
#include "base/units.h"
#include "json.h"
#include "test.h"
#include "text/app.h"
#include "text/document.h"
#include "text/marks.h"
#include "text/reader.h"
#include "view/hints.h"
#include "view/wrapping.h"

#include <stdalign.h>
#include <stdbool.h>
#include <stdint.h>
#include <stdio.h>
#include <string.h>

#define RECORD_BYTES_MAX 65536U
#define NODES_MAX 4096U
#define LINE_BYTES_MAX 8192U
#define CUTS_MAX 1024U
#define NARROW 3700U
#define HINTS_MAX 64U

static char record_text[RECORD_BYTES_MAX];
static json_node nodes[NODES_MAX];
static alignas(BK_ARENA_ALIGNMENT_BYTES_MAX) uint8_t memory_of_hints[65536];
static bk_line_rules rules;

static int64_t item_number(const json *record, uint32_t node) {
    int64_t value = 0;
    TEST_CHECK(json_integer(record, node, &value));
    return value;
}

static int64_t member_number(const json *record, const char *key) {
    return item_number(record, json_member(record, 0, key));
}

static bool member_bool(const json *record, const char *key) {
    return nodes[json_member(record, 0, key)].kind == JSON_TRUE;
}

static void rules_read(const json *record) {
    static char before[LINE_BYTES_MAX];
    static char after[LINE_BYTES_MAX];
    const uint32_t before_bytes = json_text(
        record, json_member(record, 0, "before"), before, LINE_BYTES_MAX);
    const uint32_t after_bytes = json_text(
        record, json_member(record, 0, "after"), after, LINE_BYTES_MAX);
    const uint32_t wide = (uint32_t)member_number(record, "wide");
    const int64_t indent = member_number(record, "indent");
    TEST_CHECK(indent >= BK_WRAPPING_INDENT_NONE && indent <= BK_WRAPPING_INDENT_DEEP);
    rules.widths = (bk_wrapping_widths){.narrow = NARROW,
        .wide = member_bool(record, "two") ? 2U * NARROW : wide,
        .control = wide,
        .tab_size = (uint32_t)member_number(record, "tab")};
    rules.indent = (bk_wrapping_indent)indent;
    rules.row_width = (uint64_t)member_number(record, "column") * NARROW;
    rules.is_keeping_words = member_bool(record, "keep");
    rules.is_cutting_escaped = member_bool(record, "escapes");
    TEST_CHECK(bk_wrapping_letters_set(&rules.letters, (const uint8_t *)before, before_bytes,
                   (const uint8_t *)after, after_bytes) == BK_OK);
}

static void hints_read(const json *record, bk_hints *hints, uint32_t start) {
    static char text[LINE_BYTES_MAX];
    const uint32_t list = json_member(record, 0, "hints");
    for (uint32_t index = 0; json_item(record, list, index) != JSON_NONE; index += 1) {
        const uint32_t item = json_item(record, list, index);
        const uint32_t at = start + (uint32_t)item_number(record, json_item(record, item, 0));
        const uint32_t width = json_item(record, item, 2);
        const bk_hint_options options = {
            .mark = {.range = {.start = at, .end = at}},
            .text = (const uint8_t *)text,
            .text_bytes = json_text(record, json_item(record, item, 1), text, LINE_BYTES_MAX),
            .width = nodes[width].kind == JSON_NULL ? 0 : (uint32_t)item_number(record, width),
        };
        bk_mark added;
        TEST_CHECK(bk_hints_add(hints, &options, &added) == BK_OK);
    }
}

// All the rows of a line, in steps of some letters.
static uint32_t cuts_find(
    const bk_line_source *source, uint32_t letters_max, bk_wrapping_cut *cuts) {
    bk_line_walk walk = bk_line_walk_begin(source);
    uint32_t count = 0;
    while (!bk_line_walk_is_over(source, &walk)) {
        TEST_CHECK(count < CUTS_MAX);
        if (bk_line_walk_next(source, &walk, letters_max, &cuts[count])) count += 1;
    }
    TEST_CHECK(walk.at == source->end - source->start + source->hint_bytes);
    return count;
}

static void record_check(const json *record) {
    static char text[LINE_BYTES_MAX];
    static bk_wrapping_cut cuts[CUTS_MAX];
    // Monaco does not look at lines that never wrap.
    if (member_number(record, "column") < 0) return;
    rules_read(record);
    // The line is between two others, so where it starts matters.
    const uint32_t bytes = json_text(
        record, json_member(record, 0, "text"), &text[2], LINE_BYTES_MAX - 8U);
    text[0] = ' ';
    text[1] = '\n';
    for (uint32_t at = 2; at < bytes + 2U; at += 1) {
        if (text[at] == '\n' || text[at] == '\r') return;
    }
    memcpy(&text[bytes + 2U], "\n\t.", 4);
    app_memory memory = {.allocations = 0};
    bk_document *document = app_document(&memory, text, 65536);
    const bk_reader reader = bk_document_reader(document);
    bk_arena arena = bk_arena_open(memory_of_hints, sizeof(memory_of_hints));
    bk_hints hints = bk_hints_create(&arena, HINTS_MAX, 4096);
    hints_read(record, &hints, 2);

    const bk_line_source source = bk_line_source_open(&rules, &reader, &hints, (bk_line){1});
    const uint32_t expected = json_member(record, 0, "cuts");
    const uint32_t steps[] = {UINT32_MAX, 1, 7};
    for (uint32_t step = 0; step < 3; step += 1) {
        const uint32_t count = cuts_find(&source, steps[step], cuts);
        if (nodes[expected].kind == JSON_NULL) {
            TEST_CHECK(count == 0);
            continue;
        }
        for (uint32_t index = 0; index < count; index += 1) {
            const uint32_t item = json_item(record, expected, index);
            TEST_CHECK(cuts[index].at == item_number(record, json_item(record, item, 0)));
            const int64_t width = item_number(record, json_item(record, item, 1));
            TEST_CHECK(cuts[index].width == (uint64_t)width);
        }
        TEST_CHECK(json_item(record, expected, count) != JSON_NONE);
        TEST_CHECK(json_item(record, expected, count + 1U) == JSON_NONE);
        if (bk_line_is_one_row(&source)) TEST_CHECK(count == 0);
        // Monaco does not measure the start of the other rows if there are none.
        const int64_t start = member_number(record, "start") * (int64_t)NARROW;
        if (count > 0) TEST_CHECK(source.wrapping.start_width == (uint64_t)start);
    }
    TEST_CHECK(bk_document_destroy(document) == BK_OK);
}

static void the_rows_of_monaco(void) {
    FILE *file = fopen(TEST_PARITY_FOLDER "/recorded/wrapping.jsonl", "r");
    TEST_CHECK(file != NULL);
    uint32_t count = 0;
    while (fgets(record_text, sizeof(record_text), file) != NULL) {
        json record = {.text = record_text,
            .text_bytes = (uint32_t)strlen(record_text),
            .nodes = nodes,
            .nodes_max = NODES_MAX};
        TEST_CHECK(json_parse(&record));
        record_check(&record);
        count += 1;
    }
    TEST_CHECK(fclose(file) == 0);
    TEST_CHECK(count == 1626);
}

static bk_line_rules simple_rules(uint32_t letters) {
    bk_line_rules simple = {
        .widths = {.narrow = NARROW, .wide = 2U * NARROW, .control = NARROW, .tab_size = 4},
        .row_width = (uint64_t)letters * NARROW};
    TEST_CHECK(bk_wrapping_letters_set(
                   &simple.letters, (const uint8_t *)"(", 1, (const uint8_t *)" ", 1) == BK_OK);
    return simple;
}

static void one_row_is_known_without_a_walk(void) {
    typedef struct one_row {
        const char *text;
        uint32_t letters;
        bool is_known;
    } one_row;
    static const one_row lines[] = {
        {"", 1, true},
        {"abcd", 4, true},
        {"abcde", 4, false},
        {"\ta", 4, false},
        {"\ta", 6, true},
        {"\xE4\xBD\xA0", 2, false}, // It fits, but it has three bytes. The walk says so.
        {"\xE4\xBD\xA0", 3, true},
        {"abcde", 0, true}, // Lines do not wrap.
    };
    for (uint32_t index = 0; index < sizeof(lines) / sizeof(lines[0]); index += 1) {
        app_memory memory = {.allocations = 0};
        bk_document *document = app_document(&memory, lines[index].text, 4096);
        const bk_reader reader = bk_document_reader(document);
        bk_arena arena = bk_arena_open(memory_of_hints, sizeof(memory_of_hints));
        bk_hints hints = bk_hints_create(&arena, HINTS_MAX, 4096);
        const bk_line_rules simple = simple_rules(lines[index].letters);
        const bk_line_source source = bk_line_source_open(&simple, &reader, &hints, (bk_line){0});
        TEST_CHECK(bk_line_is_one_row(&source) == lines[index].is_known);
        TEST_CHECK(bk_document_destroy(document) == BK_OK);
    }
}

// Only the blanks that come before something are an indentation.
static void a_line_of_blanks_has_no_indentation(void) {
    static const char *const lines[] = {"  a b c d", "         "};
    for (uint32_t index = 0; index < 2; index += 1) {
        app_memory memory = {.allocations = 0};
        bk_document *document = app_document(&memory, lines[index], 4096);
        const bk_reader reader = bk_document_reader(document);
        bk_arena arena = bk_arena_open(memory_of_hints, sizeof(memory_of_hints));
        bk_hints hints = bk_hints_create(&arena, HINTS_MAX, 4096);
        bk_line_rules simple = simple_rules(6);
        simple.indent = BK_WRAPPING_INDENT_SAME;
        const bk_line_source source = bk_line_source_open(&simple, &reader, &hints, (bk_line){0});
        TEST_CHECK(source.wrapping.start_width == (index == 0 ? 2U * NARROW : 0U));
        TEST_CHECK(bk_document_destroy(document) == BK_OK);
    }
}

int main(void) {
    static const test_case cases[] = {
        TEST_CASE(the_rows_of_monaco),
        TEST_CASE(one_row_is_known_without_a_walk),
        TEST_CASE(a_line_of_blanks_has_no_indentation),
    };
    return test_run(cases, sizeof(cases) / sizeof(cases[0]));
}

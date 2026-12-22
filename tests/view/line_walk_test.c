#include "view/line_walk.h"

#include "base/arena.h"
#include "base/grapheme.h"
#include "base/result.h"
#include "base/units.h"
#include "base/utf8.h"
#include "json.h"
#include "test.h"
#include "text/app.h"
#include "text/document.h"
#include "text/marks.h"
#include "text/reader.h"
#include "view/hints.h"
#include "view/widths.h"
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
static alignas(BK_ARENA_ALIGNMENT_BYTES_MAX) uint8_t memory_of_widths[1U << 20U];
static bk_widths letter_widths;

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

static uint32_t simple_count;

// Whether each letter that a person sees has one code point. A hint has its own letters.
static bool is_simple(const uint8_t *text, uint32_t bytes) {
    bk_grapheme state = {.last = 0};
    for (uint32_t at = 0; at < bytes; at += bk_utf8_letter_bytes(&text[at], bytes - at)) {
        if (!bk_grapheme_next(&state, bk_utf8_point(&text[at])) && at > 0) return false;
    }
    return true;
}

static bool record_is_simple(const json *record, const char *line, uint32_t bytes) {
    static char text[LINE_BYTES_MAX];
    if (!is_simple((const uint8_t *)line, bytes)) return false;
    const uint32_t list = json_member(record, 0, "hints");
    for (uint32_t index = 0; json_item(record, list, index) != JSON_NONE; index += 1) {
        const uint32_t item = json_item(record, json_item(record, list, index), 1);
        const uint32_t text_bytes = json_text(record, item, text, LINE_BYTES_MAX);
        if (!is_simple((const uint8_t *)text, text_bytes)) return false;
    }
    return true;
}

// The app gives each letter that is missing the width that it has without fonts.
static uint32_t widths_give(const bk_wrapping_widths *widths) {
    uint32_t given = 0;
    const bk_letter_width *letter = bk_widths_missing(&letter_widths, NULL);
    while (letter != NULL) {
        bool is_other = false;
        const uint32_t width = bk_wrapping_letter_width(widths, bk_utf8_point(letter->text), 0);
        TEST_CHECK(bk_widths_set(&letter_widths, BK_FONT_NORMAL, letter->text, letter->bytes, width,
                       &is_other) == BK_OK);
        TEST_CHECK(!is_other);
        given += 1;
        letter = bk_widths_missing(&letter_widths, letter);
    }
    TEST_CHECK(letter_widths.missing_count == 0);
    return given;
}

static void record_check(const json *record) {
    static char text[LINE_BYTES_MAX];
    static bk_wrapping_cut cuts[CUTS_MAX];
    static bk_wrapping_cut cuts_measured[CUTS_MAX];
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
    if (record_is_simple(record, &text[2], bytes)) {
        // The same widths, one by one.
        bk_widths_clear(&letter_widths);
        rules.letter_widths = &letter_widths;
        const uint32_t count = cuts_find(&source, UINT32_MAX, cuts_measured);
        const bool is_rough = letter_widths.missing_count > 0;
        TEST_CHECK(widths_give(&rules.widths) > 0 || !is_rough);
        // What is missing is as wide as without fonts, so nothing changes.
        TEST_CHECK(cuts_find(&source, 3, cuts) == count);
        TEST_CHECK(memcmp(cuts, cuts_measured, count * sizeof(cuts[0])) == 0);
        rules.letter_widths = NULL;
        TEST_CHECK(cuts_find(&source, UINT32_MAX, cuts) == count);
        TEST_CHECK(memcmp(cuts, cuts_measured, count * sizeof(cuts[0])) == 0);
        simple_count += 1;
    }
    TEST_CHECK(bk_document_destroy(document) == BK_OK);
}

static void the_rows_of_monaco(void) {
    bk_arena arena = bk_arena_open(memory_of_widths, sizeof(memory_of_widths));
    letter_widths = bk_widths_create(&arena, 1024);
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
    // Monaco cuts the letters of the others.
    TEST_CHECK(simple_count == 1137);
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

// Letters of different widths, one of them in two pieces of the text.
static void a_letter_is_never_cut(void) {
    static const char family[] = "\xF0\x9F\x91\xA9\xE2\x80\x8D\xF0\x9F\x91\xA9\xE2\x80\x8D"
                                 "\xF0\x9F\x91\xA7";
    app_memory memory = {.allocations = 0};
    bk_document *document = app_document(&memory, "i\xF0\x9F\x91\xA9mi", 4096);
    // The rest of the family is in another piece.
    app_edit(document, 5, 5, &family[4]);
    const bk_reader reader = bk_document_reader(document);
    bk_arena arena = bk_arena_open(memory_of_hints, sizeof(memory_of_hints));
    bk_hints hints = bk_hints_create(&arena, HINTS_MAX, 4096);
    bk_arena arena_widths = bk_arena_open(memory_of_widths, sizeof(memory_of_widths));
    letter_widths = bk_widths_create(&arena_widths, 8);
    bk_line_rules measured = simple_rules(3);
    measured.row_width = 100;
    measured.letter_widths = &letter_widths;
    bool is_other = false;
    const bk_font font = BK_FONT_NORMAL;
    TEST_CHECK(
        bk_widths_set(&letter_widths, font, (const uint8_t *)"i", 1, 10, &is_other) == BK_OK);
    TEST_CHECK(
        bk_widths_set(&letter_widths, font, (const uint8_t *)"m", 1, 30, &is_other) == BK_OK);
    const bk_line_source source = bk_line_source_open(&measured, &reader, &hints, (bk_line){0});
    bk_wrapping_cut cut;
    bk_line_walk walk = bk_line_walk_begin(&source);
    while (bk_line_walk_next(&source, &walk, 1, &cut) || !bk_line_walk_is_over(&source, &walk)) {
    }
    TEST_CHECK(walk.is_rough);
    TEST_CHECK(letter_widths.missing_count == 1);
    const bk_letter_width *missing = bk_widths_missing(&letter_widths, NULL);
    TEST_CHECK(missing->bytes == sizeof(family) - 1U);
    TEST_CHECK(memcmp(missing->text, family, sizeof(family) - 1U) == 0);
    TEST_CHECK(bk_widths_missing(&letter_widths, missing) == NULL);
    TEST_CHECK(bk_widths_set(&letter_widths, font, (const uint8_t *)family, sizeof(family) - 1U, 95,
                   &is_other) == BK_OK);
    walk = bk_line_walk_begin(&source);
    TEST_CHECK(bk_line_walk_next(&source, &walk, UINT32_MAX, &cut));
    TEST_CHECK(cut.at == 1 && cut.width == 10);
    TEST_CHECK(bk_line_walk_next(&source, &walk, UINT32_MAX, &cut));
    TEST_CHECK(cut.at == sizeof(family) && cut.width == 105);
    TEST_CHECK(!bk_line_walk_next(&source, &walk, UINT32_MAX, &cut));
    TEST_CHECK(!walk.is_rough && walk.wrapping.visible == 145);
    TEST_CHECK(bk_document_destroy(document) == BK_OK);
}

// The letters are 5 wide, a space is 10, and an `a` with an accent is 60.
static void one_row_is_known_with_fonts(void) {
    typedef struct one_row {
        const char *text;
        uint64_t row_width;
        bool is_known;
        bool is_cut;
    } one_row;
    static const one_row lines[] = {
        {"", 1, true, false},
        {"abc", 30, true, false},
        {"abcdefg", 40, false, false}, // It fits, but all of them could be spaces.
        {"a b c", 39, false, false},
        {"     a     b", 100, false, true},
        {"xa\xCC\x81", 50, false, true},
        {" \xCC\x81x", 50, false, true},
        {"\ta", 60, true, false},
    };
    bk_arena arena_widths = bk_arena_open(memory_of_widths, sizeof(memory_of_widths));
    letter_widths = bk_widths_create(&arena_widths, 200);
    bool is_other = false;
    for (uint32_t point = '!'; point <= '~'; point += 1) {
        const uint8_t letter = (uint8_t)point;
        TEST_CHECK(
            bk_widths_set(&letter_widths, BK_FONT_NORMAL, &letter, 1, 5, &is_other) == BK_OK);
    }
    static const char *const accents[] = {"a\xCC\x81", " \xCC\x81"};
    for (uint32_t at = 0; at < 2; at += 1) {
        TEST_CHECK(bk_widths_set(&letter_widths, BK_FONT_NORMAL, (const uint8_t *)accents[at], 3,
                       60, &is_other) == BK_OK);
    }
    for (uint32_t index = 0; index < sizeof(lines) / sizeof(lines[0]); index += 1) {
        app_memory memory = {.allocations = 0};
        bk_document *document = app_document(&memory, lines[index].text, 4096);
        const bk_reader reader = bk_document_reader(document);
        bk_arena arena = bk_arena_open(memory_of_hints, sizeof(memory_of_hints));
        bk_hints hints = bk_hints_create(&arena, HINTS_MAX, 4096);
        bk_line_rules measured = simple_rules(1);
        measured.widths = (bk_wrapping_widths){
            .narrow = 10, .wide = 20, .control = 10, .tab_size = 4};
        measured.row_width = lines[index].row_width;
        measured.letter_widths = &letter_widths;
        const bk_line_source source = bk_line_source_open(&measured, &reader, &hints, (bk_line){0});
        TEST_CHECK(bk_line_is_one_row(&source) == lines[index].is_known);
        bk_line_walk walk = bk_line_walk_begin(&source);
        bk_wrapping_cut cut;
        TEST_CHECK(bk_line_walk_next(&source, &walk, UINT32_MAX, &cut) == lines[index].is_cut);
        TEST_CHECK(!walk.is_rough);
        TEST_CHECK(bk_document_destroy(document) == BK_OK);
    }
}

int main(void) {
    static const test_case cases[] = {
        TEST_CASE(the_rows_of_monaco),
        TEST_CASE(one_row_is_known_without_a_walk),
        TEST_CASE(a_line_of_blanks_has_no_indentation),
        TEST_CASE(a_letter_is_never_cut),
        TEST_CASE(one_row_is_known_with_fonts),
    };
    return test_run(cases, sizeof(cases) / sizeof(cases[0]));
}

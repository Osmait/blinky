#include "edit/columns.h"

#include "base/result.h"
#include "base/units.h"
#include "json.h"
#include "test.h"
#include "text/app.h"
#include "text/document.h"
#include "text/letters.h"
#include "text/reader.h"
#include "text/spelled.h"

#include <stdint.h>
#include <stdio.h>
#include <string.h>

#define RECORD_BYTES_MAX 8192U
#define NODES_MAX 2048U
#define LINE_BYTES_MAX 512U

static char record_text[RECORD_BYTES_MAX];
static json_node nodes[NODES_MAX];

static int64_t number_at(const json *record, uint32_t list, uint32_t at) {
    int64_t value = 0;
    TEST_CHECK(json_integer(record, json_item(record, list, at), &value));
    return value;
}

// One line and its tab, against the visible columns and the places that Monaco gave.
static void line_check(const json *record) {
    static char text[LINE_BYTES_MAX];
    const uint32_t size = json_text(record, json_member(record, 0, "text"), text, LINE_BYTES_MAX);
    TEST_CHECK(size < LINE_BYTES_MAX);
    text[size] = '\0';
    int64_t tab_size = 0;
    TEST_CHECK(json_integer(record, json_member(record, 0, "tab"), &tab_size));
    const uint32_t tab = (uint32_t)tab_size;
    app_memory memory = {.allocations = 0};
    bk_document *document = app_document(&memory, text, 4096);
    const bk_reader reader = bk_document_reader(document);
    const uint32_t visible = json_member(record, 0, "visible");
    for (uint32_t index = 0; index < record->nodes[visible].count; index += 1) {
        const uint32_t pair = json_item(record, visible, index);
        const uint32_t byte = (uint32_t)number_at(record, pair, 0);
        const uint32_t expected = (uint32_t)number_at(record, pair, 1);
        TEST_CHECK(bk_columns_visible(&reader, (bk_line){0}, byte, tab) == expected);
    }
    TEST_CHECK(bk_columns_visible(&reader, (bk_line){0}, size + 7U, tab) ==
               bk_columns_visible(&reader, (bk_line){0}, size, tab));
    const uint32_t found = json_member(record, 0, "found");
    for (uint32_t column = 0; column < record->nodes[found].count; column += 1) {
        const uint32_t expected = (uint32_t)number_at(record, found, column);
        TEST_CHECK(bk_columns_find(&reader, (bk_line){0}, column, tab) == expected);
    }
    TEST_CHECK(bk_document_destroy(document) == BK_OK);
    // The same line after some spaces, measured as a text that is not in the document.
    static char spaced[LINE_BYTES_MAX + 8U];
    for (uint32_t spaces = 0; spaces < 4U; spaces += 1) {
        memset(spaced, ' ', spaces);
        memcpy(&spaced[spaces], text, size + 1U);
        bk_document *line = app_document(&memory, spaced, 4096);
        const bk_reader line_reader = bk_document_reader(line);
        const uint32_t whole = bk_columns_visible(&line_reader, (bk_line){0}, spaces + size, tab);
        TEST_CHECK(bk_columns_visible_after((const uint8_t *)text, size, spaces, tab) == whole);
        TEST_CHECK(bk_document_destroy(line) == BK_OK);
    }
}

static void the_columns_of_monaco(void) {
    FILE *file = fopen(TEST_PARITY_FOLDER "/recorded/columns.jsonl", "r");
    TEST_CHECK(file != NULL);
    uint32_t count = 0;
    while (fgets(record_text, sizeof(record_text), file) != NULL) {
        json record = {.text = record_text,
            .text_bytes = (uint32_t)strlen(record_text),
            .nodes = nodes,
            .nodes_max = NODES_MAX};
        TEST_CHECK(json_parse(&record));
        line_check(&record);
        count += 1;
    }
    TEST_CHECK(fclose(file) == 0);
    TEST_CHECK(count == 310);
}

// A line that is not the first one, and that a piece cuts in two.
static void other_lines_count_from_their_start(void) {
    app_memory memory = {.allocations = 0};
    bk_document *document = app_document(&memory,
        "x\n\tab\n\xE4\xBD\x95"
        "c",
        4096);
    app_edit(document, 4, 4, "\xE4\xBD\x95");
    const bk_reader reader = bk_document_reader(document);
    TEST_CHECK(bk_columns_visible(&reader, (bk_line){1}, 1, 4) == 4);
    TEST_CHECK(bk_columns_visible(&reader, (bk_line){1}, 2, 4) == 5);
    TEST_CHECK(bk_columns_visible(&reader, (bk_line){1}, 5, 4) == 7);
    TEST_CHECK(bk_columns_visible(&reader, (bk_line){2}, 3, 4) == 2);
    TEST_CHECK(bk_columns_find(&reader, (bk_line){1}, 6, 4) == 2);
    TEST_CHECK(bk_columns_find(&reader, (bk_line){1}, 7, 4) == 5);
    TEST_CHECK(bk_columns_find(&reader, (bk_line){2}, 1, 4) == 0);
    TEST_CHECK(bk_columns_find(&reader, (bk_line){2}, 3, 4) == 4);
    TEST_CHECK(bk_document_destroy(document) == BK_OK);
}

// In a row of a view, the blanks before it count for its tabs, and are not one of its bytes.
static void a_text_with_blanks_before_it(void) {
    static const char text[] = "a\t\xE6\xBC\xA2z";
    static const uint32_t visible[] = {3, 4, 8, 10, 11};
    static const uint32_t bytes[] = {0, 1, 2, 5, 6};
    const bk_letters start = bk_letters_open_text(spelled_source(text), 7, (bk_byte){0});
    for (uint32_t at = 0; at < 5; at += 1) {
        TEST_CHECK(bk_columns_visible_at(&start, bytes[at], 3, 4) == visible[at]);
        TEST_CHECK(bk_columns_find_at(&start, 6, 3, visible[at], 4) == bytes[at]);
    }
    // Before its first letter, its start; and nothing past its bytes.
    TEST_CHECK(bk_columns_find_at(&start, 6, 3, 0, 4) == 0);
    TEST_CHECK(bk_columns_find_at(&start, 6, 3, 100, 4) == 6);
    TEST_CHECK(bk_columns_find_at(&start, 2, 3, 100, 4) == 2);
    // In the middle of the tab and of the wide letter: the closest, and the one before if both are.
    TEST_CHECK(bk_columns_find_at(&start, 6, 3, 6, 4) == 1);
    TEST_CHECK(bk_columns_find_at(&start, 6, 3, 7, 4) == 2);
    TEST_CHECK(bk_columns_find_at(&start, 6, 3, 9, 4) == 2);
}

static void tab_stops(void) {
    TEST_CHECK(bk_columns_tab_after(0, 4) == 4);
    TEST_CHECK(bk_columns_tab_after(3, 4) == 4);
    TEST_CHECK(bk_columns_tab_after(4, 4) == 8);
    TEST_CHECK(bk_columns_tab_before(0, 4) == 0);
    TEST_CHECK(bk_columns_tab_before(4, 4) == 0);
    TEST_CHECK(bk_columns_tab_before(5, 4) == 4);
    TEST_CHECK(bk_columns_tab_before(8, 4) == 4);
    TEST_CHECK(bk_columns_tab_before(3, 1) == 2);
    TEST_CHECK(bk_columns_is_wide(0x4F55U));
    TEST_CHECK(bk_columns_is_wide(0x1F388U));
    TEST_CHECK(!bk_columns_is_wide('a'));
    TEST_CHECK(!bk_columns_is_wide(0xFF65U));
}

// `nextRenderTabStop` and `prevRenderTabStop`, and the same for the indentation.
static void the_tab_stops_of_monaco(void) {
    static const struct {
        uint32_t tab;
        uint32_t after[9];
        uint32_t before[10];
    } rows[] = {
        {4, {4, 4, 4, 4, 8, 8, 8, 8, 12}, {0, 0, 0, 0, 0, 4, 4, 4, 4, 8}},
        {2, {2, 2, 4, 4, 6, 6, 8, 8, 10}, {0, 0, 0, 2, 2, 4, 4, 6, 6, 8}},
        {1, {1, 2, 3, 4, 5, 6, 7, 8, 9}, {0, 0, 1, 2, 3, 4, 5, 6, 7, 8}},
    };
    for (uint32_t row = 0; row < sizeof(rows) / sizeof(rows[0]); row += 1) {
        for (uint32_t visible = 0; visible < 9; visible += 1) {
            TEST_CHECK(bk_columns_tab_after(visible, rows[row].tab) == rows[row].after[visible]);
        }
        for (uint32_t visible = 0; visible < 10; visible += 1) {
            TEST_CHECK(bk_columns_tab_before(visible, rows[row].tab) == rows[row].before[visible]);
        }
    }
}

int main(void) {
    static const test_case cases[] = {
        TEST_CASE(the_columns_of_monaco),
        TEST_CASE(other_lines_count_from_their_start),
        TEST_CASE(a_text_with_blanks_before_it),
        TEST_CASE(tab_stops),
        TEST_CASE(the_tab_stops_of_monaco),
    };
    return test_run(cases, sizeof(cases) / sizeof(cases[0]));
}

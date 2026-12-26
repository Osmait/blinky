// Asks what `oracle/suggestions.mjs` asked Monaco, which says there how the file is.
//
// Usage: suggestions_replay [FILE]
#include "features/suggestions.h"

#include "base/result.h"
#include "base/units.h"
#include "json.h"
#include "test.h"
#include "text/app.h"
#include "text/document.h"
#include "text/reader.h"

#include <stdbool.h>
#include <stddef.h>
#include <stdint.h>
#include <stdio.h>
#include <string.h>

#define FILE_NAME TEST_PARITY_FOLDER "/recorded/suggestions.jsonl"
#define LINE_BYTES_MAX (1U << 14U)
#define NODES_MAX 64U
#define TEXT_BYTES_MAX (1U << 12U)
#define WRONG_SHOWN_MAX 10U

static const char *file_name = FILE_NAME;

static uint32_t number_of(const json *record, uint32_t list, uint32_t at) {
    int64_t value = 0;
    TEST_CHECK(json_integer(record, json_item(record, list, at), &value));
    TEST_CHECK(value >= 0 && value <= UINT32_MAX);
    return (uint32_t)value;
}

static uint32_t text_of(const json *record, uint32_t list, uint32_t at, char *text) {
    const uint32_t size = json_text(record, json_item(record, list, at), text, TEXT_BYTES_MAX);
    TEST_CHECK(size < TEXT_BYTES_MAX);
    text[size] = 0;
    return size;
}

static bool repeat_is(const json *record, const bk_reader *reader, const bk_suggestion_edit *edit) {
    static char expected[TEXT_BYTES_MAX];
    const uint32_t answer = json_item(record, 0, 7);
    bk_suggestion_edit found = {.start = {0}};
    const bool is_there = bk_suggestion_repeat(reader, edit, (bk_byte){number_of(record, 0, 4)},
        (bk_byte){number_of(record, 0, 5)}, &found);
    if (is_there != (record->nodes[answer].kind == JSON_ARRAY)) return false;
    if (!is_there) return true;
    const uint32_t size = text_of(record, answer, 2, expected);
    if (found.start.at != number_of(record, answer, 0)) return false;
    if (found.end.at != number_of(record, answer, 1) || found.text.size != size) return false;
    return size == 0 || memcmp(found.text.text, expected, size) == 0;
}

static bool question_play(const json *record) {
    static char text[TEXT_BYTES_MAX];
    static char suggestion[TEXT_BYTES_MAX];
    (void)text_of(record, 0, 0, text);
    const uint32_t size = text_of(record, 0, 3, suggestion);
    const bk_suggestion_edit edit = {.start = {number_of(record, 0, 1)},
        .end = {number_of(record, 0, 2)},
        .text = {.text = (const uint8_t *)suggestion, .size = size}};
    app_memory memory = {.allocations = 0};
    bk_document *document = app_document(&memory, text, 65536);
    const bk_reader reader = bk_document_reader(document);
    bk_suggestion_line cursor = bk_suggestion_line_open(
        &reader, (bk_byte){number_of(record, 0, 4)});
    const bool is_seen = bk_suggestion_agrees(&reader, &edit, &cursor);
    const bool is_same = is_seen == (number_of(record, 0, 6) == 1U) &&
                         repeat_is(record, &reader, &edit);
    TEST_CHECK(bk_document_destroy(document) == BK_OK);
    return is_same;
}

static void as_in_monaco(void) {
    static char line[LINE_BYTES_MAX];
    static json_node nodes[NODES_MAX];
    FILE *file = fopen(file_name, "rb");
    TEST_CHECK(file != NULL);
    uint32_t played = 0;
    uint32_t wrong = 0;
    while (fgets(line, sizeof(line), file) != NULL) {
        const size_t size = strlen(line);
        TEST_CHECK(line[size - 1U] == '\n');
        json record = {
            .text = line, .text_bytes = (uint32_t)size, .nodes = nodes, .nodes_max = NODES_MAX};
        TEST_CHECK(json_parse(&record));
        played += 1;
        if (question_play(&record)) continue;
        wrong += 1;
        if (wrong <= WRONG_SHOWN_MAX) (void)printf("line %u: %s", played, line);
    }
    (void)printf("%u questions, %u wrong\n", played, wrong);
    TEST_CHECK(fclose(file) == 0);
    TEST_CHECK(played > 0);
    TEST_CHECK(wrong == 0);
}

int main(int count, char **arguments) {
    static const test_case cases[] = {
        TEST_CASE(as_in_monaco),
    };
    if (count > 1) file_name = arguments[1];
    return test_run(cases, sizeof(cases) / sizeof(cases[0]));
}

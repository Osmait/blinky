// Asks what `oracle/places.mjs` asked Monaco, which says there how the file is.
//
// Usage: places_replay [FILE]
#include "features/far_place.h"

#include "json.h"
#include "test.h"

#include <stdbool.h>
#include <stddef.h>
#include <stdint.h>
#include <stdio.h>
#include <string.h>

#define FILE_NAME TEST_PARITY_FOLDER "/recorded/places.jsonl"
#define LINE_BYTES_MAX 2048U
#define NODES_MAX 256U
#define WRONG_SHOWN_MAX 10U
#define ANSWER 6U // Of a question about a window.

static const char *file_name = FILE_NAME;

static uint32_t number_of(const json *record, uint32_t list, uint32_t at) {
    int64_t value = 0;
    TEST_CHECK(json_integer(record, json_item(record, list, at), &value));
    TEST_CHECK(value >= 0);
    return (uint32_t)value;
}

static bool place_is_right(const json *record) {
    bk_far_line lines[BK_FAR_LINES_MAX];
    const uint32_t list = json_item(record, 0, 0);
    const uint32_t count = record->nodes[list].count;
    TEST_CHECK(count <= BK_FAR_LINES_MAX);
    for (uint32_t index = 0; index < count; index += 1) {
        const uint32_t line = json_item(record, list, index);
        lines[index] = (bk_far_line){.line = number_of(record, line, 0),
            .top = number_of(record, line, 1),
            .height = number_of(record, line, 2),
            .width = number_of(record, line, 3)};
    }
    const bk_far_question question = {.lines = lines,
        .count = count,
        .line = number_of(record, 0, 1),
        .width = number_of(record, 0, 2),
        .width_all = number_of(record, 0, 3),
        .preview_width = number_of(record, 0, 4),
        .preview_height = number_of(record, 0, 5)};
    bk_far_place place = {.top = 0};
    const bool is_there = bk_far_place_of(&question, &place);
    const uint32_t answer = json_item(record, 0, ANSWER);
    if (record->nodes[answer].kind != JSON_ARRAY) return !is_there;
    return is_there && place.left == number_of(record, answer, 0) &&
           place.top == number_of(record, answer, 1) &&
           place.width == number_of(record, answer, 2) &&
           place.height == number_of(record, answer, 3) &&
           place.is_over == (number_of(record, answer, 4) != 0);
}

static bool reveal_is_right(const json *record) {
    const uint32_t scrolled = bk_far_reveal(number_of(record, 0, 0), number_of(record, 0, 1),
        number_of(record, 0, 2), number_of(record, 0, 3));
    return scrolled == number_of(record, 0, 4);
}

static void as_in_monaco(void) {
    static char line[LINE_BYTES_MAX];
    static json_node nodes[NODES_MAX];
    FILE *file = fopen(file_name, "rb");
    TEST_CHECK(file != NULL);
    uint32_t count = 0;
    uint32_t wrong = 0;
    while (fgets(line, sizeof(line), file) != NULL) {
        const size_t size = strlen(line);
        TEST_CHECK(line[size - 1U] == '\n');
        json record = {
            .text = line, .text_bytes = (uint32_t)size, .nodes = nodes, .nodes_max = NODES_MAX};
        TEST_CHECK(json_parse(&record));
        count += 1;
        const bool is_window = record.nodes[json_item(&record, 0, 0)].kind == JSON_ARRAY;
        if (is_window ? place_is_right(&record) : reveal_is_right(&record)) continue;
        wrong += 1;
        if (wrong <= WRONG_SHOWN_MAX) (void)printf("line %u: %s", count, line);
    }
    (void)printf("%u questions, %u wrong\n", count, wrong);
    TEST_CHECK(fclose(file) == 0);
    TEST_CHECK(count > 0);
    TEST_CHECK(wrong == 0);
}

int main(int count, char **arguments) {
    static const test_case cases[] = {
        TEST_CASE(as_in_monaco),
    };
    if (count > 1) file_name = arguments[1];
    return test_run(cases, sizeof(cases) / sizeof(cases[0]));
}

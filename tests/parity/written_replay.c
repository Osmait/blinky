// Asks what `oracle/written.mjs` asked Monaco, which says there how the file is.
//
// Usage: written_replay [FILE]
#include "base/result.h"
#include "base/tree_nodes.h"
#include "base/units.h"
#include "json.h"
#include "language/addresses.h"
#include "language/lookalikes.h"
#include "language/tint_write.h"
#include "language/tints.h"
#include "test.h"
#include "text/app.h"
#include "text/blocks.h"
#include "text/document.h"
#include "text/reader.h"

#include <stdbool.h>
#include <stddef.h>
#include <stdint.h>
#include <stdio.h>
#include <string.h>

#define FILE_NAME TEST_PARITY_FOLDER "/recorded/written.jsonl"
#define TEXT_BYTES_MAX (1U << 14U)
#define LINE_BYTES_MAX (1U << 16U)
#define NODES_MAX 4096U
#define WRONG_SHOWN_MAX 10U
#define STEP_BYTES 7U

static const char *file_name = FILE_NAME;

static uint32_t number_of(const json *record, uint32_t list, uint32_t at) {
    int64_t value = 0;
    TEST_CHECK(json_integer(record, json_item(record, list, at), &value));
    TEST_CHECK(value >= 0);
    return (uint32_t)value;
}

static bool links_play(const json *record, const bk_reader *reader) {
    const uint32_t answers = json_item(record, 0, 2);
    const uint32_t to = bk_reader_end(reader).of[BK_SUM_BYTES];
    bk_addresses links = bk_addresses_open(reader, (bk_line){0});
    uint32_t count = 0;
    while (true) {
        uint32_t bytes = STEP_BYTES;
        bk_address link;
        const bk_addresses_state state = bk_addresses_next(reader, &links, to, &bytes, &link);
        if (state == BK_ADDRESSES_DONE) return count == record->nodes[answers].count;
        if (state == BK_ADDRESSES_MORE) continue;
        if (count == record->nodes[answers].count) return false;
        const uint32_t answer = json_item(record, answers, count);
        if (link.start != number_of(record, answer, 0)) return false;
        if (link.end != number_of(record, answer, 1)) return false;
        count += 1;
    }
}

static bool tints_play(const json *record, const bk_reader *reader) {
    const uint32_t answers = json_item(record, 0, 2);
    const uint32_t to = bk_reader_end(reader).of[BK_SUM_BYTES];
    bk_tints tints = bk_tints_open(reader, (bk_line){0});
    uint32_t count = 0;
    while (true) {
        uint32_t bytes = STEP_BYTES;
        bk_tint_found found;
        const bk_tints_state state = bk_tints_next(reader, &tints, to, &bytes, &found);
        if (state == BK_TINTS_DONE) return count == record->nodes[answers].count;
        if (state == BK_TINTS_MORE) continue;
        if (count == record->nodes[answers].count) return false;
        const uint32_t answer = json_item(record, answers, count);
        const uint32_t numbers[] = {found.start, found.end, found.tint.red, found.tint.green,
            found.tint.blue, found.tint.alpha};
        for (uint32_t index = 0; index < 6U; index += 1) {
            if (numbers[index] != number_of(record, answer, index)) return false;
        }
        count += 1;
    }
}

static bool looks_play(const json *record, const bk_reader *reader) {
    uint32_t allowed[BK_LOOKALIKE_ALLOWED_MAX];
    const uint32_t has = json_item(record, 0, 2);
    const uint32_t languages = json_item(record, 0, 3);
    const uint32_t points = json_item(record, 0, 4);
    const uint32_t answers = json_item(record, 0, 5);
    bk_lookalike_options options = {.allowed = allowed,
        .allowed_count = record->nodes[points].count,
        .has_foreign = number_of(record, has, 0) != 0,
        .has_invisible = number_of(record, has, 1) != 0,
        .has_ambiguous = number_of(record, has, 2) != 0};
    TEST_CHECK(options.allowed_count <= BK_LOOKALIKE_ALLOWED_MAX);
    for (uint32_t index = 0; index < options.allowed_count; index += 1) {
        allowed[index] = number_of(record, points, index);
    }
    for (uint32_t index = 0; index < record->nodes[languages].count; index += 1) {
        char name[16];
        const uint32_t size = json_text(
            record, json_item(record, languages, index), name, sizeof(name));
        options.languages |= bk_lookalike_language(name, size);
    }
    const uint32_t to = bk_reader_end(reader).of[BK_SUM_BYTES];
    bk_lookalikes lookalikes = bk_lookalikes_open(reader, (bk_line){0});
    uint32_t count = 0;
    while (true) {
        uint32_t bytes = STEP_BYTES;
        bk_lookalike found;
        const bk_lookalikes_state state = bk_lookalikes_next(
            reader, &options, &lookalikes, to, &bytes, &found);
        if (state == BK_LOOKALIKES_DONE) return count == record->nodes[answers].count;
        if (state == BK_LOOKALIKES_MORE) continue;
        if (count == record->nodes[answers].count) return false;
        const uint32_t answer = json_item(record, answers, count);
        const uint32_t numbers[] = {found.start, found.end, (uint32_t)found.kind, found.like};
        for (uint32_t index = 0; index < 4U; index += 1) {
            if (numbers[index] != number_of(record, answer, index)) return false;
        }
        count += 1;
    }
}

static bool write_play(const json *record) {
    const bk_tint tint = {.red = (uint8_t)number_of(record, 0, 1),
        .green = (uint8_t)number_of(record, 0, 2),
        .blue = (uint8_t)number_of(record, 0, 3),
        .alpha = (uint16_t)number_of(record, 0, 4)};
    static const bk_tint_form forms[] = {BK_TINT_RGB, BK_TINT_HSL, BK_TINT_HEX};
    for (uint32_t index = 0; index < 3U; index += 1) {
        char expected[64];
        char text[BK_TINT_TEXT_MAX];
        const uint32_t size = json_text(
            record, json_item(record, 0, 5U + index), expected, sizeof(expected));
        if (bk_tint_write(&tint, forms[index], text) != size) return false;
        if (memcmp(text, expected, size) != 0) return false;
    }
    return true;
}

static bool question_play(const json *record) {
    static char text[TEXT_BYTES_MAX];
    char kind[8] = "";
    TEST_CHECK(json_text(record, json_item(record, 0, 0), kind, sizeof(kind)) < sizeof(kind));
    if (strcmp(kind, "write") == 0) return write_play(record);
    const uint32_t size = json_text(record, json_item(record, 0, 1), text, sizeof(text));
    TEST_CHECK(size < sizeof(text));
    text[size] = 0;
    app_memory memory = {.allocations = 0};
    bk_document *document = app_document(&memory, text, 65536);
    const bk_reader reader = bk_document_reader(document);
    bool is_same = false;
    if (strcmp(kind, "links") == 0) is_same = links_play(record, &reader);
    if (strcmp(kind, "tints") == 0) is_same = tints_play(record, &reader);
    if (strcmp(kind, "looks") == 0) is_same = looks_play(record, &reader);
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

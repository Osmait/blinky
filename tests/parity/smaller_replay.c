// Asks what `oracle/smaller.mjs` asked Monaco, which says there how the file is.
//
// Usage: smaller_replay [FILE]
#include "features/smaller_edits.h"

#include "blinky.h"

#include "base/arena.h"
#include "base/result.h"
#include "json.h"
#include "test.h"
#include "text/app.h"
#include "text/document.h"

#include <stdalign.h>
#include <stdbool.h>
#include <stddef.h>
#include <stdint.h>
#include <stdio.h>
#include <string.h>

#define FILE_NAME TEST_PARITY_FOLDER "/recorded/smaller.jsonl"
#define LINE_BYTES_MAX (1U << 17U)
#define NODES_MAX 8192U
#define EDITS_MAX 512U
#define TEXT_BYTES_MAX (1U << 16U)
#define MEMORY_BYTES (4U << 20U)
#define WRONG_SHOWN_MAX 10U

static const char *file_name = FILE_NAME;

static uint32_t number_of(const json *record, uint32_t list, uint32_t at) {
    int64_t value = 0;
    TEST_CHECK(json_integer(record, json_item(record, list, at), &value));
    TEST_CHECK(value >= 0);
    return (uint32_t)value;
}

static uint32_t edits_read(const json *record, uint32_t list, blk_edit *edits, char *texts) {
    const uint32_t count = record->nodes[list].count;
    TEST_CHECK(count <= EDITS_MAX);
    uint32_t used = 0;
    for (uint32_t index = 0; index < count; index += 1) {
        const uint32_t edit = json_item(record, list, index);
        const uint32_t size = json_text(
            record, json_item(record, edit, 2), &texts[used], TEXT_BYTES_MAX - used);
        TEST_CHECK(size < TEXT_BYTES_MAX - used);
        edits[index] = (blk_edit){.start = number_of(record, edit, 0),
            .end = number_of(record, edit, 1),
            .text = (const uint8_t *)&texts[used],
            .text_bytes = size};
        used += size;
    }
    return count;
}

static bool question_play(bk_smaller *smaller, const json *record) {
    static char text[TEXT_BYTES_MAX];
    static char given_texts[TEXT_BYTES_MAX];
    static char left_texts[TEXT_BYTES_MAX];
    static blk_edit given[EDITS_MAX];
    static blk_edit left[EDITS_MAX];
    const uint32_t size = json_text(record, json_item(record, 0, 0), text, sizeof(text) - 1U);
    TEST_CHECK(size < sizeof(text));
    text[size] = 0;
    const uint32_t given_count = edits_read(record, json_item(record, 0, 2), given, given_texts);
    const uint32_t left_count = edits_read(record, json_item(record, 0, 3), left, left_texts);
    app_memory memory = {.allocations = 0};
    bk_document *document = app_document(&memory, text, 65536);
    TEST_CHECK(bk_smaller_run(smaller, document, given, given_count, number_of(record, 0, 1) == 1,
                   UINT64_MAX) == BK_OK);
    TEST_CHECK(bk_document_destroy(document) == BK_OK);
    TEST_CHECK(!smaller->is_coarse);
    if (smaller->count != left_count) return false;
    for (uint32_t index = 0; index < left_count; index += 1) {
        const blk_edit *edit = &smaller->edits[index];
        if (edit->start != left[index].start || edit->end != left[index].end) return false;
        if (edit->text_bytes != left[index].text_bytes) return false;
        if (memcmp(edit->text, left[index].text, (size_t)edit->text_bytes) != 0) return false;
    }
    return true;
}

static void as_in_monaco(void) {
    static char line[LINE_BYTES_MAX];
    static json_node nodes[NODES_MAX];
    static alignas(BK_ARENA_ALIGNMENT_BYTES_MAX) uint8_t memory[MEMORY_BYTES];
    bk_arena arena = bk_arena_open(memory, sizeof(memory));
    const bk_smaller_limits limits = {.letters = {.letters_max = 8192, .rounds_max = 400},
        .edits_max = EDITS_MAX,
        .text_bytes_max = TEXT_BYTES_MAX};
    bk_smaller smaller = bk_smaller_create(&arena, &limits);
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
        if (question_play(&smaller, &record)) continue;
        wrong += 1;
        if (wrong <= WRONG_SHOWN_MAX) (void)printf("line %u: %.300s\n", played, line);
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

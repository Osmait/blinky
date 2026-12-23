// Asks what `oracle/ghosts.mjs` asked Monaco, which says there how the file is.
//
// Usage: ghosts_replay [FILE]
#include "features/ghost_text.h"

#include "base/arena.h"
#include "base/result.h"
#include "features/letter_diff.h"
#include "json.h"
#include "rules/grammar.h"
#include "test.h"
#include "text/app.h"
#include "text/document.h"
#include "text/reader.h"

#include <stdalign.h>
#include <stdbool.h>
#include <stddef.h>
#include <stdint.h>
#include <stdio.h>
#include <string.h>

#define FILE_NAME TEST_PARITY_FOLDER "/recorded/ghosts.jsonl"
#define LINE_BYTES_MAX (1U << 14U)
#define NODES_MAX 1024U
#define TEXT_BYTES_MAX (1U << 12U)
#define PARTS_MAX 256U
#define MEMORY_BYTES (4U << 20U)
#define WRONG_SHOWN_MAX 10U

static const char *file_name = FILE_NAME;

static int64_t number_of(const json *record, uint32_t list, uint32_t at) {
    int64_t value = 0;
    TEST_CHECK(json_integer(record, json_item(record, list, at), &value));
    return value;
}

static bool ghost_is(const json *record, uint32_t answer, const bk_ghost_question *question,
    const bk_ghost_parts *parts) {
    static char expected[TEXT_BYTES_MAX];
    if (parts->count != record->nodes[answer].count) return false;
    for (uint32_t index = 0; index < parts->count; index += 1) {
        const bk_ghost_part *part = &parts->parts[index];
        const uint32_t own = json_item(record, answer, index);
        if (part->place.at != number_of(record, own, 0)) return false;
        if ((part->is_preview ? 1 : 0) != number_of(record, own, 2)) return false;
        const uint32_t size = json_text(
            record, json_item(record, own, 1), expected, TEXT_BYTES_MAX);
        TEST_CHECK(size < TEXT_BYTES_MAX);
        if (part->end - part->start != size) return false;
        if (memcmp(&question->text[part->start], expected, size) != 0) return false;
    }
    return true;
}

static bool question_play(bk_letter_diff *diff, const json *record) {
    static char text[TEXT_BYTES_MAX];
    static char suggestion[TEXT_BYTES_MAX];
    static bk_ghost_part parts[PARTS_MAX];
    const uint32_t text_bytes = json_text(record, json_item(record, 0, 0), text, TEXT_BYTES_MAX);
    TEST_CHECK(text_bytes < TEXT_BYTES_MAX);
    text[text_bytes] = 0;
    const uint32_t size = json_text(record, json_item(record, 0, 3), suggestion, TEXT_BYTES_MAX);
    TEST_CHECK(size < TEXT_BYTES_MAX);
    const int64_t mode = number_of(record, 0, 4);
    const int64_t cursor = number_of(record, 0, 5);
    const bk_ghost_question question = {.start = {(uint32_t)number_of(record, 0, 1)},
        .end = {(uint32_t)number_of(record, 0, 2)},
        .text = (const uint8_t *)suggestion,
        .text_bytes = size,
        .preview_bytes = (uint32_t)number_of(record, 0, 6),
        .cursor = cursor < 0 ? BK_INDEX_NONE : (uint32_t)cursor,
        .mode = (bk_ghost_mode)mode};
    app_memory memory = {.allocations = 0};
    bk_document *document = app_document(&memory, text, 65536);
    const bk_reader reader = bk_document_reader(document);
    bk_ghost_parts found = {.parts = parts, .max = PARTS_MAX};
    const bool is_shown = bk_ghost_text(&reader, &question, diff, &found);
    const uint32_t answer = json_item(record, 0, 7);
    const bool is_same = is_shown == (record->nodes[answer].kind == JSON_ARRAY) &&
                         (!is_shown || ghost_is(record, answer, &question, &found));
    TEST_CHECK(bk_document_destroy(document) == BK_OK);
    return is_same;
}

static void as_in_monaco(void) {
    static char line[LINE_BYTES_MAX];
    static json_node nodes[NODES_MAX];
    static alignas(BK_ARENA_ALIGNMENT_BYTES_MAX) uint8_t memory[MEMORY_BYTES];
    bk_arena arena = bk_arena_open(memory, sizeof(memory));
    const bk_letter_diff_limits limits = {.letters_max = BK_GHOST_LETTERS_MAX, .rounds_max = 300};
    bk_letter_diff diff = bk_letter_diff_create(&arena, &limits);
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
        if (question_play(&diff, &record)) continue;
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

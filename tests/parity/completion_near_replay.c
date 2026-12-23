// Asks what `oracle/completion-near.mjs` asked Monaco, which says there how the file is.
//
// Usage: completion_near_replay [FILE]
#include "base/arena.h"
#include "base/result.h"
#include "base/tree_nodes.h"
#include "base/units.h"
#include "features/completion_list.h"
#include "features/completion_near.h"
#include "json.h"
#include "rules/names.h"
#include "test.h"
#include "text/app.h"
#include "text/document.h"
#include "text/positions.h"
#include "text/reader.h"

#include <stdalign.h>
#include <stdbool.h>
#include <stddef.h>
#include <stdint.h>
#include <stdio.h>
#include <string.h>

#define FILE_NAME TEST_PARITY_FOLDER "/recorded/completion-near.jsonl"
#define LINE_BYTES_MAX (1U << 16U)
#define TEXT_BYTES_MAX (1U << 14U)
#define NODES_MAX 4096U
#define ITEMS_MAX 32U
#define BLOCKS_MAX 128U
#define WRONG_SHOWN_MAX 5U

static const char *file_name = FILE_NAME;
static alignas(BK_ARENA_ALIGNMENT_BYTES_MAX) uint8_t memory[1U << 15U];
static bk_completion_list list;
static bk_completion_near near;

static uint32_t number_of(const json *record, uint32_t from, uint32_t at) {
    int64_t value = 0;
    TEST_CHECK(json_integer(record, json_item(record, from, at), &value));
    TEST_CHECK(value >= 0);
    return (uint32_t)value;
}

static bk_name text_of(const json *record, uint32_t node, char *to) {
    const uint32_t size = json_text(record, node, to, TEXT_BYTES_MAX);
    TEST_CHECK(size < TEXT_BYTES_MAX);
    to[size] = '\0';
    return (bk_name){.text = (const uint8_t *)to, .size = size};
}

static uint32_t blocks_read(const json *record, uint32_t node, bk_completion_block *blocks) {
    const uint32_t count = record->nodes[node].count;
    TEST_CHECK(count <= BLOCKS_MAX);
    for (uint32_t at = 0; at < count; at += 1) {
        const uint32_t block = json_item(record, node, at);
        blocks[at] = (bk_completion_block){
            .start = number_of(record, block, 0), .end = number_of(record, block, 1)};
    }
    return count;
}

static bool text_play(const json *record, uint32_t *asked) {
    static char texts[3][TEXT_BYTES_MAX];
    static uint8_t line[TEXT_BYTES_MAX];
    bk_completion_block blocks[BLOCKS_MAX];
    app_memory app = {0};
    const bk_name text = text_of(record, json_item(record, 0, 0), texts[0]);
    bk_document *document = app_document(&app, texts[0], TEXT_BYTES_MAX);
    TEST_CHECK(text.size == strlen(texts[0]));
    const bk_reader reader = bk_document_reader(document);
    const bk_tree_sums cursor = bk_reader_place(&reader, (bk_byte){number_of(record, 0, 1)});
    const bk_position position = bk_position_of(&reader, &cursor, BK_ENCODING_UTF16);
    const bk_completion_near_ask ask = {.reader = &reader,
        .line = line,
        .line_bytes_max = sizeof(line),
        .blocks = blocks,
        .blocks_count = blocks_read(record, json_item(record, 0, 2), blocks),
        .line_at = position.line.at,
        .word = text_of(record, json_item(record, 0, 3), texts[1])};
    const uint32_t items = json_item(record, 0, 4);
    const uint32_t count = record->nodes[items].count;
    list.count = 0;
    list.texts_used = 0;
    for (uint32_t at = 0; at < count; at += 1) {
        const uint32_t item = json_item(record, items, at);
        const uint32_t place = position.column - number_of(record, item, 2);
        const uint32_t kind = number_of(record, item, 1);
        const bk_completion_add add = {.place = place, .word_start = place, .word_end = place};
        const bk_completion_proposal proposal = {
            .label = text_of(record, json_item(record, item, 0), texts[2]),
            .kind = (bk_completion_kind)kind};
        TEST_CHECK(bk_completion_list_add(&list, &add, &proposal));
    }
    const uint32_t *distances = bk_completion_near_find(&near, &list, &ask);
    TEST_CHECK((distances == NULL) == (ask.blocks_count == 0));
    bool is_same = true;
    for (uint32_t at = 0; at < count; at += 1) {
        const uint32_t expected = number_of(record, json_item(record, items, at), 3);
        is_same = is_same && expected == (distances == NULL ? 0 : distances[at]);
    }
    *asked += count;
    TEST_CHECK(bk_document_destroy(document) == BK_OK);
    return is_same;
}

static void as_in_monaco(void) {
    static char line[LINE_BYTES_MAX];
    static json_node nodes[NODES_MAX];
    bk_arena arena = bk_arena_open(memory, sizeof(memory));
    list = bk_completion_list_create(&arena, ITEMS_MAX, 4096);
    near = bk_completion_near_create(&arena, ITEMS_MAX);
    FILE *file = fopen(file_name, "rb");
    TEST_CHECK(file != NULL);
    uint32_t played = 0;
    uint32_t asked = 0;
    uint32_t wrong = 0;
    while (fgets(line, sizeof(line), file) != NULL) {
        const size_t size = strlen(line);
        TEST_CHECK(line[size - 1U] == '\n');
        json record = {
            .text = line, .text_bytes = (uint32_t)size, .nodes = nodes, .nodes_max = NODES_MAX};
        TEST_CHECK(json_parse(&record));
        played += 1;
        if (text_play(&record, &asked)) continue;
        wrong += 1;
        if (wrong <= WRONG_SHOWN_MAX) (void)printf("line %u: %s", played, line);
    }
    (void)printf("%u texts with %u proposals, %u texts wrong\n", played, asked, wrong);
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

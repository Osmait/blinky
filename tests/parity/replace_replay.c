// Compares what is written in the place of a match with what Monaco writes. `oracle/replace.mjs`
// wrote it, and says there how the file is.
//
// Usage: replace_replay [FILE]
#include "base/arena.h"
#include "base/units.h"
#include "features/replace.h"
#include "json.h"
#include "rules/pattern_match.h"
#include "rules/pieces.h"
#include "test.h"
#include "text/search.h"

#include <stdalign.h>
#include <stdbool.h>
#include <stddef.h>
#include <stdint.h>
#include <stdio.h>
#include <string.h>

#define FILE_NAME TEST_PARITY_FOLDER "/recorded/replace.jsonl"
#define LINE_BYTES_MAX (1U << 16U)
#define NODES_MAX 256U
#define GROUPS_MAX 32U
#define TEXT_BYTES_MAX 4096U

static const char *file_name = FILE_NAME;

static bool flag_read(const json *record, const char *key) {
    const uint32_t node = json_member(record, 0, key);
    TEST_CHECK(node != JSON_NONE);
    TEST_CHECK(record->nodes[node].kind == JSON_TRUE || record->nodes[node].kind == JSON_FALSE);
    return record->nodes[node].kind == JSON_TRUE;
}

static uint32_t text_read(const json *record, const char *key, uint8_t *text) {
    const uint32_t node = json_member(record, 0, key);
    TEST_CHECK(node != JSON_NONE);
    return json_text(record, node, (char *)text, TEXT_BYTES_MAX);
}

// The groups go one after the other in a text, whose pieces are of a few letters.
static uint32_t groups_read(const json *record, bk_match *groups, bk_pattern_text *put) {
    static char text[PIECES_TEXT_BYTES_MAX];
    const uint32_t list = json_member(record, 0, "groups");
    TEST_CHECK(list != JSON_NONE);
    const uint32_t count = record->nodes[list].count;
    TEST_CHECK(count <= GROUPS_MAX);
    uint32_t size = 0;
    uint32_t node = list + 1U;
    for (uint32_t index = 0; index < count; index += 1) {
        const bool is_there = record->nodes[node].kind != JSON_NULL;
        groups[index] = (bk_match){.start = {size + 1U}, .end = {size}};
        if (is_there) {
            groups[index].start.at = size;
            size += json_text(record, node, &text[size], (uint32_t)sizeof(text) - size);
            groups[index].end.at = size;
        }
        node = record->nodes[node].next;
    }
    TEST_CHECK(pieces_put((const uint8_t *)text, size, 1U + (size % 5U), put));
    for (uint32_t index = 0; index < count; index += 1) {
        groups[index].start.at += put->pieces_start;
        groups[index].end.at += put->pieces_start;
    }
    return count;
}

static bool record_play(const json *record) {
    static alignas(BK_ARENA_ALIGNMENT_BYTES_MAX) uint8_t memory[(TEXT_BYTES_MAX * 14U) + 256U];
    static uint8_t source[TEXT_BYTES_MAX];
    static uint8_t expected[TEXT_BYTES_MAX];
    static uint8_t made[TEXT_BYTES_MAX * 4U];
    bk_arena arena = bk_arena_open(memory, sizeof(memory));
    bk_replacement self = bk_replacement_create(&arena, TEXT_BYTES_MAX);
    const uint32_t source_bytes = text_read(record, "source", source);
    bk_replacement_set(
        &self, source, source_bytes, flag_read(record, "regex"), flag_read(record, "keep"));
    bk_match groups[GROUPS_MAX];
    bk_pattern_text put;
    const uint32_t count = groups_read(record, groups, &put);
    const uint32_t size = bk_replacement_write(
        &self, put.pieces, groups, count, made, sizeof(made));
    const uint32_t expected_bytes = text_read(record, "text", expected);
    return size == expected_bytes && memcmp(made, expected, size) == 0;
}

static void as_in_monaco(void) {
    static char line[LINE_BYTES_MAX];
    static json_node nodes[NODES_MAX];
    FILE *file = fopen(file_name, "rb");
    TEST_CHECK(file != NULL);
    uint32_t records = 0;
    uint32_t wrong = 0;
    while (fgets(line, sizeof(line), file) != NULL) {
        const size_t size = strlen(line);
        TEST_CHECK(line[size - 1U] == '\n');
        json record = {.text = line,
            .text_bytes = (uint32_t)size - 1U,
            .nodes = nodes,
            .nodes_max = NODES_MAX};
        TEST_CHECK(json_parse(&record));
        records += 1;
        if (record_play(&record)) continue;
        wrong += 1;
        if (wrong <= 10U) (void)fputs(line, stdout);
    }
    (void)printf("%u replacements, %u wrong\n", records, wrong);
    TEST_CHECK(fclose(file) == 0);
    TEST_CHECK(records > 0);
    TEST_CHECK(wrong == 0);
}

int main(int count, char **arguments) {
    static const test_case cases[] = {
        TEST_CASE(as_in_monaco),
    };
    if (count > 1) file_name = arguments[1];
    return test_run(cases, sizeof(cases) / sizeof(cases[0]));
}

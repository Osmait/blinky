// Asks what `oracle/fuzzy.mjs` asked Monaco, which says there how the file is.
//
// Usage: fuzzy_replay [FILE]
#include "base/arena.h"
#include "features/fuzzy.h"
#include "features/fuzzy_text.h"
#include "json.h"
#include "rules/names.h"
#include "test.h"

#include <stdalign.h>
#include <stdbool.h>
#include <stddef.h>
#include <stdint.h>
#include <stdio.h>
#include <string.h>

#define FILE_NAME TEST_PARITY_FOLDER "/recorded/fuzzy.jsonl"
#define TEXT_BYTES_MAX 4096U
#define LINE_BYTES_MAX (1U << 16U)
#define NODES_MAX 1024U
#define ROOM_BYTES (1U << 17U)
#define WRONG_SHOWN_MAX 10U

static const char *file_name = FILE_NAME;

typedef enum replay_question {
    REPLAY_SCORE,
    REPLAY_GRACEFUL,
    REPLAY_AGGRESSIVE,
    REPLAY_ANY,
} replay_question;

static alignas(BK_ARENA_ALIGNMENT_BYTES_MAX) uint8_t memory[ROOM_BYTES];

static uint32_t number_of(const json *record, uint32_t at) {
    int64_t value = 0;
    TEST_CHECK(json_integer(record, json_item(record, 0, at), &value));
    TEST_CHECK(value >= 0);
    return (uint32_t)value;
}

static bk_name text_of(const json *record, uint32_t at, char *to) {
    const uint32_t size = json_text(record, json_item(record, 0, at), to, TEXT_BYTES_MAX);
    TEST_CHECK(size < TEXT_BYTES_MAX);
    return (bk_name){.text = (const uint8_t *)to, .size = size};
}

static bool is_same(const json *record, bool is_match, int32_t score, const bk_fuzzy_places *places,
    uint32_t word_start) {
    const uint32_t answer = json_item(record, 0, 7);
    if (record->nodes[answer].kind == JSON_NULL) return !is_match;
    if (!is_match) return false;
    if (record->nodes[answer].count != places->count + 2U) return false;
    int64_t value = 0;
    TEST_CHECK(json_integer(record, json_item(record, answer, 0), &value));
    if (value != score) return false;
    TEST_CHECK(json_integer(record, json_item(record, answer, 1), &value));
    if (value != (int64_t)word_start) return false;
    for (uint32_t at = 0; at < places->count; at += 1) {
        TEST_CHECK(json_integer(record, json_item(record, answer, at + 2U), &value));
        if (value != (int64_t)places->at[at]) return false;
    }
    return true;
}

static bool question_play(bk_fuzzy_room *room, const json *record) {
    static char texts[2][TEXT_BYTES_MAX];
    static bk_fuzzy_pattern pattern;
    static bk_fuzzy_text word;
    const uint32_t question = number_of(record, 0);
    bk_fuzzy_pattern_read(&pattern, text_of(record, 1, texts[0]), question != REPLAY_SCORE);
    bk_fuzzy_read(&word, text_of(record, 3, texts[1]));
    const bk_fuzzy_ask ask = {.word = &word,
        .pattern_start = number_of(record, 2),
        .word_start = number_of(record, 4),
        .options = {.is_weak_allowed = number_of(record, 5) == 1U,
            .is_whole_better = number_of(record, 6) == 1U}};
    bk_fuzzy_places places = {.count = 0};
    int32_t score = 0;
    bool is_match = true;
    if (question == REPLAY_SCORE) {
        is_match = bk_fuzzy_score(room, &pattern.text, &ask, &score, &places);
    } else if (question == REPLAY_ANY) {
        score = bk_fuzzy_any(room, &pattern.text, &ask, &places);
    } else {
        is_match = bk_fuzzy_graceful(
            room, &pattern, &ask, question == REPLAY_AGGRESSIVE, &score, &places);
    }
    // The bits never say that something that matches does not.
    const uint64_t letters = bk_fuzzy_letters_from(&pattern.text, ask.pattern_start);
    const uint64_t all = bk_fuzzy_letters(text_of(record, 3, texts[1]));
    if (is_match && question != REPLAY_ANY) TEST_CHECK((letters & ~all) == 0);
    return is_same(record, is_match, score, &places, ask.word_start);
}

static void as_in_monaco(void) {
    static char line[LINE_BYTES_MAX];
    static json_node nodes[NODES_MAX];
    bk_arena arena = bk_arena_open(memory, sizeof(memory));
    bk_fuzzy_room room = bk_fuzzy_room_create(&arena);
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
        if (question_play(&room, &record)) continue;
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

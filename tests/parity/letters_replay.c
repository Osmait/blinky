// Asks what `oracle/letters.mjs` asked Monaco, which says there how the file is.
//
// Usage: letters_replay [FILE]
#include "features/letter_diff.h"

#include "base/arena.h"
#include "json.h"
#include "test.h"

#include <stdalign.h>
#include <stdbool.h>
#include <stddef.h>
#include <stdint.h>
#include <stdio.h>
#include <string.h>

#define FILE_NAME TEST_PARITY_FOLDER "/recorded/letters.jsonl"
#define LINE_BYTES_MAX (1U << 18U)
#define NODES_MAX 16384U
#define LETTERS_MAX 4096U
#define ROUNDS_MAX 1447U // The ones of Monaco, so the long ones are cut at the same places.
#define MEMORY_BYTES (20U << 20U)
#define WRONG_SHOWN_MAX 10U

static const char *file_name = FILE_NAME;

static uint32_t number_of(const json *record, uint32_t list, uint32_t at) {
    int64_t value = 0;
    TEST_CHECK(json_integer(record, json_item(record, list, at), &value));
    TEST_CHECK(value >= 0);
    return (uint32_t)value;
}

// The code points of a text that is known to be good.
static uint32_t letters_of(const json *record, uint32_t at, uint32_t *letters) {
    static char text[LINE_BYTES_MAX];
    const uint32_t size = json_text(record, json_item(record, 0, at), text, sizeof(text));
    TEST_CHECK(size < sizeof(text));
    uint32_t count = 0;
    for (uint32_t index = 0; index < size;) {
        const uint8_t first = (uint8_t)text[index];
        const uint32_t bytes = first < 0x80U ? 1U : first < 0xE0U ? 2U : first < 0xF0U ? 3U : 4U;
        uint32_t letter = bytes == 1U ? first : first & (0x7FU >> bytes);
        for (uint32_t next = 1; next < bytes; next += 1) {
            letter = (letter << 6U) | ((uint8_t)text[index + next] & 0x3FU);
        }
        TEST_CHECK(count < LETTERS_MAX);
        letters[count] = letter;
        count += 1;
        index += bytes;
    }
    return count;
}

static bool question_play(bk_letter_diff *diff, const json *record) {
    diff->counts[0] = letters_of(record, 0, diff->letters[0]);
    diff->counts[1] = letters_of(record, 1, diff->letters[1]);
    TEST_CHECK(bk_letter_diff_run(diff, number_of(record, 0, 2) == 1, UINT64_MAX));
    const uint32_t answer = json_item(record, 0, 3);
    if (diff->changes_count != record->nodes[answer].count) return false;
    for (uint32_t index = 0; index < diff->changes_count; index += 1) {
        const bk_letter_change *change = &diff->changes[index];
        const uint32_t expected = json_item(record, answer, index);
        if (change->start[0] != number_of(record, expected, 0)) return false;
        if (change->count[0] != number_of(record, expected, 1)) return false;
        if (change->start[1] != number_of(record, expected, 2)) return false;
        if (change->count[1] != number_of(record, expected, 3)) return false;
    }
    return true;
}

static void as_in_monaco(void) {
    static char line[LINE_BYTES_MAX];
    static json_node nodes[NODES_MAX];
    static alignas(BK_ARENA_ALIGNMENT_BYTES_MAX) uint8_t memory[MEMORY_BYTES];
    bk_arena arena = bk_arena_open(memory, sizeof(memory));
    const bk_letter_diff_limits limits = {.letters_max = LETTERS_MAX, .rounds_max = ROUNDS_MAX};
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

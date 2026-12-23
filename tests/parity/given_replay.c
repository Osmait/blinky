// Plays what `oracle/given.mjs` recorded: tokens that come from outside of Monaco, after edits and
// answers. It says there how the file is.
//
// Usage: given_replay [FILE]
#include "blinky.h"

#include "base/arena.h"
#include "base/result.h"
#include "edit/tokens.h"
#include "json.h"
#include "language/given_tokens.h"
#include "test.h"
#include "text/app.h"
#include "text/document.h"
#include "text/edit.h"
#include "text/marks.h"
#include "text/room.h"

#include <inttypes.h>
#include <stdalign.h>
#include <stdbool.h>
#include <stddef.h>
#include <stdint.h>
#include <stdio.h>
#include <string.h>

#define FILE_NAME TEST_PARITY_FOLDER "/recorded/given.jsonl"
#define LINE_BYTES_MAX (1U << 18U)
#define NODES_MAX (1U << 16U)
#define TEXT_MAX 8192U
#define GIVEN_MAX 1024U
#define EDITS_MAX 4U
#define COLOURS_MAX 1024U

static const char *file_name = FILE_NAME;

typedef struct player {
    json record;
    app_memory memory;
    bk_document *document;
    bk_given given;
} player;

static uint32_t item(const player *self, uint32_t list, uint32_t at) {
    const uint32_t node = json_item(&self->record, list, at);
    TEST_CHECK(node != JSON_NONE);
    return node;
}

static uint32_t number(const player *self, uint32_t node) {
    int64_t value = 0;
    TEST_CHECK(json_integer(&self->record, node, &value));
    TEST_CHECK(value >= 0 && value <= UINT32_MAX);
    return (uint32_t)value;
}

static uint32_t number_at(const player *self, uint32_t list, uint32_t at) {
    return number(self, item(self, list, at));
}

// Three numbers for each token. Each call goes to the next one.
static bk_given_token token_read(const player *self, uint32_t *node) {
    uint32_t values[3];
    for (uint32_t index = 0; index < 3; index += 1) {
        values[index] = number(self, *node);
        *node = self->record.nodes[*node].next;
    }
    return (bk_given_token){.start = values[0], .end = values[1], .value = values[2]};
}

static bool tokens_are(const player *self, uint32_t list) {
    const uint32_t count = self->record.nodes[list].count / 3U;
    uint32_t node = list + 1U;
    bk_given_walk walk = bk_given_search(
        &self->given, (bk_mark_range){.start = 0, .end = TEXT_MAX});
    bk_given_token found;
    for (uint32_t index = 0; index < count; index += 1) {
        const bk_given_token expected = token_read(self, &node);
        if (!bk_given_next(&self->given, &walk, &found)) return false;
        if (found.start != expected.start || found.end != expected.end) return false;
        if (found.value != expected.value) return false;
    }
    return !bk_given_next(&self->given, &walk, &found);
}

static bool step_edit(player *self, uint32_t step) {
    static char texts[EDITS_MAX][64];
    blk_edit edits[EDITS_MAX];
    const uint32_t list = item(self, step, 1);
    const uint32_t count = self->record.nodes[list].count;
    TEST_CHECK(count <= EDITS_MAX);
    for (uint32_t index = 0; index < count; index += 1) {
        const uint32_t edit = item(self, list, index);
        const uint32_t size = json_text(
            &self->record, item(self, edit, 2), texts[index], sizeof(texts[index]));
        edits[index] = (blk_edit){.start = number_at(self, edit, 0),
            .end = number_at(self, edit, 1),
            .text = (const uint8_t *)texts[index],
            .text_bytes = size};
    }
    const bk_edit_batch batch = {.edits = edits, .count = count, .forgets = true};
    const uint64_t version = self->document->version;
    bk_answer answer;
    TEST_CHECK(bk_document_edit(self->document, &batch, &answer) == BK_OK);
    TEST_CHECK(self->document->version == version + 1U);
    return tokens_are(self, item(self, step, 2));
}

static bool step_set(player *self, uint32_t step) {
    static bk_given_token tokens[GIVEN_MAX];
    const uint32_t list = item(self, step, 4);
    const uint32_t count = self->record.nodes[list].count / 3U;
    TEST_CHECK(count <= GIVEN_MAX);
    uint32_t node = list + 1U;
    for (uint32_t index = 0; index < count; index += 1) tokens[index] = token_read(self, &node);
    const bk_given_answer answer = {
        .version = self->document->version - number_at(self, step, 1),
        .range = {.start = number_at(self, step, 2), .end = number_at(self, step, 3)},
        .tokens = tokens,
        .count = count,
    };
    uint32_t left_out = 0;
    TEST_CHECK(bk_given_set(&self->given, &answer, &left_out) == BK_OK);
    TEST_CHECK(left_out == 0);
    return tokens_are(self, item(self, step, 5));
}

static bool step_merge(const player *self, uint32_t step) {
    static bk_token colours[COLOURS_MAX];
    static bk_token tokens[COLOURS_MAX];
    static bk_given_values values[COLOURS_MAX];
    const uint32_t list = item(self, step, 3);
    const uint32_t count = self->record.nodes[list].count;
    TEST_CHECK(count <= COLOURS_MAX);
    for (uint32_t index = 0; index < count; index += 1) {
        colours[index] = (bk_token){.start = number_at(self, list, index), .type = index};
    }
    const uint32_t start = number_at(self, step, 1);
    const bk_given_line line = {
        .start = start, .end = number_at(self, step, 2) - start, .tokens = colours, .count = count};
    bk_given_merged made = {.tokens = tokens, .values = values, .max = COLOURS_MAX};
    bk_given_merge(&self->given, &line, 0, &made);
    const uint32_t expected = item(self, step, 4);
    if (self->record.nodes[expected].count != made.count * 3U) return false;
    for (uint32_t index = 0; index < made.count; index += 1) {
        const uint32_t value = values[index].of[0] == BK_GIVEN_NONE ? 0 : values[index].of[0];
        if (number_at(self, expected, index * 3U) != tokens[index].start) return false;
        if (number_at(self, expected, (index * 3U) + 1U) != tokens[index].type) return false;
        if (number_at(self, expected, (index * 3U) + 2U) != value) return false;
    }
    return true;
}

// Which step is wrong, or how many there are.
static uint32_t record_play(player *self) {
    static alignas(BK_ARENA_ALIGNMENT_BYTES_MAX) uint8_t memory[128U * 1024U];
    static char text[TEXT_MAX];
    const uint32_t node = json_member(&self->record, 0, "text");
    TEST_CHECK(node != JSON_NONE);
    const uint32_t size = json_text(&self->record, node, text, sizeof(text) - 1U);
    text[size] = '\0';
    self->memory = (app_memory){.allocations = 0};
    self->document = app_document(&self->memory, text, TEXT_MAX);
    bk_arena arena = bk_arena_open(memory, sizeof(memory));
    self->given = bk_given_create(&arena, GIVEN_MAX, false);
    TEST_CHECK(bk_given_attach(&self->given, self->document) == BK_OK);
    const uint32_t steps = json_member(&self->record, 0, "steps");
    TEST_CHECK(steps != JSON_NONE);
    uint32_t at = 0;
    for (; at < self->record.nodes[steps].count; at += 1) {
        const uint32_t step = item(self, steps, at);
        char kind[8];
        const uint32_t kind_bytes = json_text(
            &self->record, item(self, step, 0), kind, sizeof(kind) - 1U);
        kind[kind_bytes] = '\0';
        bool is_same = false;
        if (strcmp(kind, "edit") == 0) {
            is_same = step_edit(self, step);
        } else if (strcmp(kind, "set") == 0) {
            is_same = step_set(self, step);
        } else {
            TEST_CHECK(strcmp(kind, "merge") == 0);
            is_same = step_merge(self, step);
        }
        if (!is_same) break;
    }
    bk_given_detach(&self->given);
    TEST_CHECK(bk_document_destroy(self->document) == BK_OK);
    return at;
}

static void as_in_monaco(void) {
    static char line[LINE_BYTES_MAX];
    static json_node nodes[NODES_MAX];
    static player self;
    FILE *file = fopen(file_name, "rb");
    TEST_CHECK(file != NULL);
    uint32_t records = 0;
    uint32_t wrong = 0;
    uint32_t steps_total = 0;
    while (fgets(line, sizeof(line), file) != NULL) {
        const size_t size = strlen(line);
        TEST_CHECK(line[size - 1U] == '\n');
        self.record = (json){.text = line,
            .text_bytes = (uint32_t)size - 1U,
            .nodes = nodes,
            .nodes_max = NODES_MAX};
        TEST_CHECK(json_parse(&self.record));
        records += 1;
        const uint32_t steps = json_member(&self.record, 0, "steps");
        const uint32_t played = record_play(&self);
        steps_total += played;
        if (played == self.record.nodes[steps].count) continue;
        wrong += 1;
        const uint32_t seed = json_member(&self.record, 0, "seed");
        (void)printf("seed %" PRIu32 ": step %" PRIu32 "\n", number(&self, seed), played);
    }
    (void)printf(
        "%" PRIu32 " texts, %" PRIu32 " steps, %" PRIu32 " wrong\n", records, steps_total, wrong);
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

// `limit_full` of the answer of a command, with bytes at random and with a command for each limit.
#include "api/limits_model.h"

#define BLK_UNSTABLE
#include "blinky.h"

#include "test.h"
#include "text/app.h"

#include <stdint.h>

#define RUNS 3000U
#define BYTES_MAX 384U

static uint32_t random_next(uint32_t *state) {
    *state = (*state * 1664525U) + 1013904223U;
    return *state >> 16U;
}

static void only_that_limit(void) {
    uint8_t data[BYTES_MAX];
    uint32_t state = 7;
    uint32_t seen = 0;
    for (uint32_t run = 0; run < RUNS; run += 1) {
        for (uint32_t at = 0; at < BYTES_MAX; at += 1) data[at] = (uint8_t)random_next(&state);
        data[0] %= 128U; // The rest is for the command and its limits.
        seen |= limits_model_run(data, BYTES_MAX);
    }
    // Each one was found, or the test looks at nothing.
    const uint32_t all = (1U << BLK_FULL_TEXT) | (1U << BLK_FULL_UNDO_STEPS) |
                         (1U << BLK_FULL_ANCHORS) | (1U << BLK_FULL_EDITS) |
                         (1U << BLK_FULL_EDITS_TEXT) | (1U << BLK_FULL_LINE) |
                         (1U << BLK_FULL_SORT_LINES) | (1U << BLK_FULL_FIND) |
                         (1U << BLK_FULL_SNIPPET_MARKERS) | (1U << BLK_FULL_SNIPPET_BYTES) |
                         (1U << BLK_FULL_SNIPPET_EDITS);
    TEST_CHECK((seen & all) == (all));
}

typedef struct world {
    app_memory memory;
    blk_document *document;
    blk_editor *editor;
} world;

static void world_open(world *self) {
    self->memory = (app_memory){.allocations = 0};
    const blk_document_options document = {.size = sizeof(document),
        .allocator = app_allocator(&self->memory),
        .text_bytes_max = 65536};
    TEST_CHECK(blk_document_create(&document, &self->document) == BLK_OK);
    const blk_editor_options editor = {.size = sizeof(editor),
        .cursors_max = 1,
        .allocator = app_allocator(&self->memory),
        .document = self->document};
    TEST_CHECK(blk_editor_create(&editor, &self->editor) == BLK_OK);
}

static void world_close(world *self) {
    blk_editor_destroy(self->editor);
    TEST_CHECK(blk_document_destroy(self->document) == BLK_OK);
    TEST_CHECK(self->memory.alive == 0);
}

static void other_edits_of_a_suggestion(void) {
    world self;
    world_open(&self);
    blk_suggestions *suggestions = NULL;
    const blk_suggestions_options options = {.size = sizeof(options),
        .allocator = app_allocator(&self.memory),
        .editor = self.editor,
        .edits_max = 1};
    TEST_CHECK(blk_suggestions_create(&options, &suggestions) == BLK_OK);
    const blk_edit others[2] = {{.start = 0}, {.start = 0}};
    blk_editor_answer answer = {.size = sizeof(answer), .missing_bytes = 9};
    TEST_CHECK(blk_suggestions_accept(suggestions, BLK_SUGGESTIONS_ALL, others, 2, &answer) ==
               BLK_LIMIT_REACHED);
    TEST_CHECK((answer.limit_full) == (BLK_FULL_OTHER_EDITS));
    TEST_CHECK((answer.missing_bytes) == (0));
    blk_suggestions_destroy(suggestions);
    world_close(&self);
}

int main(void) {
    static const test_case cases[] = {
        TEST_CASE(only_that_limit), TEST_CASE(other_edits_of_a_suggestion)};
    return test_run(cases, sizeof(cases) / sizeof(cases[0]));
}

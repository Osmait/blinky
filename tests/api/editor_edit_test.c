// Edits of the app through its editor: `blk_editor_edit`.
#include "api/editor_edit_model.h"

#define BLK_UNSTABLE
#include "blinky.h"

#include "test.h"
#include "text/app.h"

#include <stdint.h>
#include <string.h>

#define RUNS 400U
#define BYTES_MAX 256U
#define EDITS_MAX 4U

static void as_a_plain_text(void) {
    uint8_t data[BYTES_MAX];
    uint32_t state = 5;
    for (uint32_t run = 0; run < RUNS; run += 1) {
        for (uint32_t at = 0; at < BYTES_MAX; at += 1) {
            state = (state * 1664525U) + 1013904223U;
            data[at] = (uint8_t)(state >> 16U);
        }
        editor_edit_model_run(data, BYTES_MAX);
    }
}

typedef struct world {
    app_memory memory;
    blk_document *document;
    blk_editor *editor;
} world;

static const uint8_t *letters(const char *text) {
    return (const uint8_t *)text;
}

static void world_open(world *self, uint32_t settings_flags, uint64_t text_bytes_max) {
    self->memory = (app_memory){.allocations = 0};
    const blk_document_options document = {.size = sizeof(document),
        .allocator = app_allocator(&self->memory),
        .text = letters("abc"),
        .text_bytes = 3,
        .text_bytes_max = text_bytes_max};
    TEST_CHECK(blk_document_create(&document, &self->document) == BLK_OK);
    const blk_editor_settings settings = {.size = sizeof(settings), .flags = settings_flags};
    const blk_editor_options editor = {.size = sizeof(editor),
        .allocator = app_allocator(&self->memory),
        .document = self->document,
        .edits_max = EDITS_MAX,
        .cursors_max = 1,
        .settings = &settings};
    TEST_CHECK(blk_editor_create(&editor, &self->editor) == BLK_OK);
}

static void world_close(world *self) {
    blk_editor_destroy(self->editor);
    TEST_CHECK(blk_document_destroy(self->document) == BLK_OK);
    TEST_CHECK(self->memory.alive == 0);
}

static void refused(world *self, const blk_edit *edits, uint32_t count, blk_result expected) {
    blk_editor_answer answer = {.size = sizeof(answer)};
    TEST_CHECK(blk_editor_edit(self->editor, edits, count, &answer) == expected);
    TEST_CHECK(blk_editor_edit(self->editor, edits, count, NULL) == expected);
    TEST_CHECK(answer.is_edited == 0);
    uint8_t text[8];
    uint64_t size = 0;
    TEST_CHECK(
        blk_text_read(blk_document_text(self->document), 0, text, sizeof(text), &size) == BLK_OK);
    TEST_CHECK(size == 3 && memcmp(text, "abc", 3) == 0);
}

static void what_is_refused(void) {
    world self;
    world_open(&self, 0, 65536);
    const blk_edit past = {.start = 1, .end = 4};
    refused(&self, &past, 1, BLK_INVALID);
    const blk_edit back = {.start = 2, .end = 1};
    refused(&self, &back, 1, BLK_INVALID);
    const blk_edit without = {.text = NULL, .text_bytes = 2};
    refused(&self, &without, 1, BLK_INVALID);
    const blk_edit half = {.text = letters("\xC3"), .text_bytes = 1};
    refused(&self, &half, 1, BLK_INVALID);
    const blk_edit both[2] = {{.start = 0, .end = 2}, {.start = 1, .end = 3}};
    refused(&self, both, 2, BLK_INVALID);
    const blk_edit flags = {.end = 1, .flags = 2};
    refused(&self, &flags, 1, BLK_UNSUPPORTED);
    refused(&self, NULL, 1, BLK_INVALID);
    refused(&self, NULL, 0, BLK_NOTHING_TO_DO);
    const blk_edit nothing = {.start = 1, .end = 1};
    refused(&self, &nothing, 1, BLK_NOTHING_TO_DO);
    world_close(&self);
}

static void type(world *self, const char *letter) {
    const blk_editor_command key = {.size = sizeof(key),
        .kind = BLK_DO_TYPE,
        .flags = BLK_HOW_KEYBOARD,
        .text = letters(letter),
        .text_bytes = 1};
    TEST_CHECK(blk_editor_do(self->editor, &key, NULL) == BLK_OK);
}

// An app that was refused in the middle of a word: one undo still takes the word back.
static void a_refused_one_ends_no_word(void) {
    blk_edit edits[EDITS_MAX + 1U];
    for (uint32_t at = 0; at <= EDITS_MAX; at += 1) {
        edits[at] = (blk_edit){.text = letters("X"), .text_bytes = 1};
    }
    const blk_edit past = {.start = 1, .end = 99};
    for (uint32_t run = 0; run < 3; run += 1) {
        world self;
        world_open(&self, 0, 65536);
        type(&self, "v");
        const uint32_t count = run == 1 ? 1U : EDITS_MAX + 1U;
        const blk_result expected = run == 1 ? BLK_INVALID : BLK_LIMIT_REACHED;
        if (run > 0) {
            TEST_CHECK(
                blk_editor_edit(self.editor, run == 1 ? &past : edits, count, NULL) == expected);
        }
        type(&self, "w");
        const blk_editor_command undo = {.size = sizeof(undo), .kind = BLK_DO_UNDO};
        TEST_CHECK(blk_editor_do(self.editor, &undo, NULL) == BLK_OK);
        uint8_t text[8];
        uint64_t size = 0;
        TEST_CHECK(blk_text_read(blk_document_text(self.document), 0, text, sizeof(text), &size) ==
                   BLK_OK);
        TEST_CHECK(size == 3 && memcmp(text, "abc", 3) == 0);
        world_close(&self);
    }
}

static void more_edits_than_the_editor_has(void) {
    world self;
    world_open(&self, 0, 65536);
    blk_edit edits[EDITS_MAX + 1U];
    for (uint32_t at = 0; at <= EDITS_MAX; at += 1) {
        edits[at] = (blk_edit){
            .start = at % 4U, .end = at % 4U, .text = letters("x"), .text_bytes = 1};
    }
    refused(&self, edits, EDITS_MAX + 1U, BLK_LIMIT_REACHED);
    blk_editor_answer answer = {.size = sizeof(answer)};
    TEST_CHECK(blk_editor_edit(self.editor, edits, EDITS_MAX + 1U, &answer) == BLK_LIMIT_REACHED);
    TEST_CHECK(answer.limit_full == BLK_FULL_EDITS && answer.missing_bytes == 0);
    world_close(&self);
}

static void room_is_reserved_and_it_fits(void) {
    world self;
    world_open(&self, 0, 8);
    const blk_edit edit = {.start = 3, .end = 3, .text = letters("0123456789"), .text_bytes = 10};
    blk_editor_answer answer = {.size = sizeof(answer)};
    TEST_CHECK(blk_editor_edit(self.editor, &edit, 1, &answer) == BLK_LIMIT_REACHED);
    TEST_CHECK(answer.limit_full == BLK_FULL_TEXT && answer.missing_bytes > 0);
    TEST_CHECK(blk_document_reserve(self.document, answer.missing_bytes) == BLK_OK);
    TEST_CHECK(blk_editor_edit(self.editor, &edit, 1, &answer) == BLK_OK);
    TEST_CHECK(answer.is_edited == 1);
    world_close(&self);
}

static void an_editor_that_only_reads(void) {
    world self;
    world_open(&self, BLK_SETTING_READ_ONLY, 65536);
    const blk_edit edit = {.start = 0, .end = 1};
    refused(&self, &edit, 1, BLK_NOTHING_TO_DO);
    world_close(&self);
}

int main(void) {
    static const test_case cases[] = {TEST_CASE(as_a_plain_text), TEST_CASE(what_is_refused),
        TEST_CASE(a_refused_one_ends_no_word), TEST_CASE(more_edits_than_the_editor_has),
        TEST_CASE(room_is_reserved_and_it_fits), TEST_CASE(an_editor_that_only_reads)};
    return test_run(cases, sizeof(cases) / sizeof(cases[0]));
}

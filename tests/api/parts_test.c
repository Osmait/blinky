// The colours, the brackets, the indentation and the folds of a document that gets more room.
#define BLK_UNSTABLE
#include "blinky.h"

#include "api/parts_model.h"
#include "test.h"
#include "text/app.h"

#include <stdint.h>
#include <string.h>

#define TEXT_BYTES 4096U // With two bytes in each line, they are more than the usual ones.
#define RESERVES_MAX 31U

static void text_make(char *text) {
    static const char piece[] = "a{\n\n b;\n b;\n}\n\n\n";
    for (uint32_t at = 0; at < TEXT_BYTES; at += 1) text[at] = piece[at % (sizeof(piece) - 1U)];
}

static void insert(blk_document *document, uint64_t place, const char *text) {
    const blk_edit edit = {
        .start = place, .end = place, .text = (const uint8_t *)text, .text_bytes = strlen(text)};
    const blk_command command = {.size = sizeof(command), .edits = &edit, .count = 1};
    TEST_CHECK(blk_document_edit(document, &command, NULL) == BLK_OK);
}

// What the task started from: after reserving, the lines after the old room were plain, and
// everybody said that the work was done.
static void the_lines_after_the_old_room_have_all(void) {
    static char text[TEXT_BYTES];
    text_make(text);
    static parts_app self;
    static parts_app model;
    // The usual limits of a document that is small for what it will have.
    parts_open(&self, "", 0, (parts_limits){.text_bytes_max = 4096});
    parts_open(&model, "", 0, (parts_limits){.text_bytes_max = 1U << 20U});
    parts_run(&self);
    TEST_CHECK(blk_document_reserve(self.document, 1U << 18U) == BLK_OK);
    for (uint32_t turn = 0; turn < 8; turn += 1) {
        const blk_edit edit = {.text = (const uint8_t *)text, .text_bytes = TEXT_BYTES};
        const blk_command command = {.size = sizeof(command), .edits = &edit, .count = 1};
        TEST_CHECK(blk_document_edit(self.document, &command, NULL) == BLK_OK);
        TEST_CHECK(blk_document_edit(model.document, &command, NULL) == BLK_OK);
    }
    parts_run(&self);
    parts_run(&model);
    TEST_CHECK(!parts_are_full(&self));
    parts_check_same(&self, &model);
    parts_close(&model);
    parts_close(&self);
}

// One that is full gets out of it, and what it knew is not made again.
static void one_that_is_full_goes_on(void) {
    static char text[TEXT_BYTES];
    text_make(text);
    static parts_app self;
    static parts_app model;
    parts_open(&self, text, TEXT_BYTES,
        (parts_limits){.text_bytes_max = 1U << 20U, .lines_max = 100, .brackets_max = 10});
    parts_open(&model, text, TEXT_BYTES, (parts_limits){.text_bytes_max = 1U << 20U});
    parts_run(&self);
    parts_run(&model);
    TEST_CHECK(parts_are_full(&self));
    TEST_CHECK(blk_document_reserve(self.document, 1) == BLK_OK);
    blk_document_colours_info colours = {.size = sizeof(colours)};
    TEST_CHECK(blk_document_colours_info_get(self.colours, &colours) == BLK_OK);
    TEST_CHECK(colours.lines_known == 99 && colours.is_full == 0);
    blk_document_indents_info indents = {.size = sizeof(indents)};
    TEST_CHECK(blk_document_indents_info_get(self.indents, &indents) == BLK_OK);
    TEST_CHECK(indents.lines_known == 100 && indents.is_full == 0);
    parts_run(&self);
    // The brackets have twice the room each time.
    for (uint32_t turn = 0; parts_are_full(&self); turn += 1) {
        TEST_CHECK(turn < 10);
        TEST_CHECK(blk_document_reserve(self.document, 1) == BLK_OK);
        parts_run(&self);
    }
    parts_check_same(&self, &model);
    parts_close(&model);
    parts_close(&self);
}

// What was folded stays so, and an edit in the middle of the work does not lose anything.
static void folds_stay_folded(void) {
    static parts_app self;
    static parts_app model;
    static const char text[] = "a {\n  b\n}\nc {\n  d {\n    e\n  }\n}\n";
    parts_open(
        &self, text, strlen(text), (parts_limits){.text_bytes_max = 1U << 20U, .lines_max = 4});
    parts_open(&model, text, strlen(text), (parts_limits){.text_bytes_max = 1U << 20U});
    parts_run(&self);
    const blk_folds_command fold = {.size = sizeof(fold), .kind = BLK_FOLDS_DO_FOLD_ALL};
    TEST_CHECK(blk_folds_do(self.folds, &fold) == BLK_OK);
    TEST_CHECK(blk_document_reserve(self.document, 64) == BLK_OK);
    blk_folds_info info = {.size = sizeof(info)};
    TEST_CHECK(blk_folds_info_get(self.folds, &info) == BLK_OK);
    TEST_CHECK(info.is_stale == 1);
    insert(self.document, 9, "\n");
    insert(model.document, 9, "\n");
    parts_run(&self);
    parts_run(&model);
    parts_check_same(&self, &model);
    blk_fold found = {.start_line = 0};
    TEST_CHECK(blk_folds_get(self.folds, 0, &found) == BLK_OK);
    TEST_CHECK(found.start_line == 0 && found.is_collapsed == 1);
    parts_close(&model);
    parts_close(&self);
}

// Without memory for one of them, nothing changes in any.
static void all_of_them_or_none(void) {
    static parts_app self;
    parts_open(&self, "a\n{\n}\nb\n", 8,
        (parts_limits){.text_bytes_max = 4096, .lines_max = 3, .brackets_max = 1});
    parts_run(&self);
    blk_document_info before = {.size = sizeof(before)};
    TEST_CHECK(blk_document_info_get(self.document, &before) == BLK_OK);
    const uint32_t alive = self.memory.alive;
    // The three parts, and the text.
    for (uint32_t call = 1; call <= 4; call += 1) {
        self.memory.fails_at = self.memory.allocations + call;
        TEST_CHECK(blk_document_reserve(self.document, 4096) == BLK_OUT_OF_MEMORY);
        self.memory.fails_at = 0;
        TEST_CHECK(self.memory.alive == alive);
        blk_document_info after = {.size = sizeof(after)};
        TEST_CHECK(blk_document_info_get(self.document, &after) == BLK_OK);
        TEST_CHECK(after.reserved_bytes == before.reserved_bytes);
        blk_document_colours_info colours = {.size = sizeof(colours)};
        TEST_CHECK(blk_document_colours_info_get(self.colours, &colours) == BLK_OK);
        TEST_CHECK(colours.lines_max == 2 && colours.is_full == 1);
    }
    for (uint32_t turn = 0; turn < RESERVES_MAX; turn += 1) {
        TEST_CHECK(blk_document_reserve(self.document, 1) == BLK_OK);
        parts_run(&self);
        // One block for each part at most, whatever it had before.
        TEST_CHECK(self.memory.alive <= alive + 3U + turn + 1U);
    }
    TEST_CHECK(!parts_are_full(&self));
    TEST_CHECK(blk_document_reserve(self.document, 1) == BLK_LIMIT_REACHED);
    TEST_CHECK(self.memory.alive <= alive + 3U + RESERVES_MAX);
    parts_close(&self);
}

static void any_mix_is_as_the_model(void) {
    test_random random = {.state = 20};
    static uint8_t data[400];
    for (uint32_t turn = 0; turn < 30; turn += 1) {
        for (uint32_t at = 0; at < sizeof(data); at += 1) {
            data[at] = (uint8_t)(test_random_next(&random) >> 8U);
        }
        parts_model_run(data, sizeof(data));
    }
}

int main(void) {
    static const test_case cases[] = {TEST_CASE(the_lines_after_the_old_room_have_all),
        TEST_CASE(one_that_is_full_goes_on), TEST_CASE(folds_stay_folded),
        TEST_CASE(all_of_them_or_none), TEST_CASE(any_mix_is_as_the_model)};
    return test_run(cases, sizeof(cases) / sizeof(cases[0]));
}

#define BLK_UNSTABLE
#include "blinky.h"
#include "blinky_large.h"
#include "large/model.h"
#include "large/world.h"
#include "test.h"

#include <stdint.h>
#include <string.h>

#define ACTION_COUNT 2048U
#define SEED_COUNT 25U // In each of the four cases, which run at the same time.

static void random_actions(uint32_t first) {
    static uint8_t actions[ACTION_COUNT];
    for (uint32_t seed = first; seed < first + SEED_COUNT; seed += 1) {
        test_random random = {.state = seed};
        for (uint32_t index = 0; index < ACTION_COUNT; index += 1) {
            actions[index] = (uint8_t)test_random_next(&random);
        }
        large_model_run(actions, ACTION_COUNT);
    }
}

static void random_actions_equal_the_model(void) {
    random_actions(0);
}

static void more_actions_equal_the_model(void) {
    random_actions(SEED_COUNT);
}

static void other_actions_equal_the_model(void) {
    random_actions(2U * SEED_COUNT);
}

static void the_last_actions_equal_the_model(void) {
    random_actions(3U * SEED_COUNT);
}

static void file_set(world *self, const char *line, uint32_t count) {
    *self = (world){.file_bytes = 0};
    for (uint32_t index = 0; index < count; index += 1) {
        memcpy(&self->file[self->file_bytes], line, strlen(line));
        self->file_bytes += (uint32_t)strlen(line);
    }
}

// Rows of the screen that are more than an eighth of the window, and one that is all of it.
static void a_screen_as_large_as_the_window(void) {
    static world self;
    file_set(&self, "x", 4000);
    world_open(&self, 64, 512);
    uint64_t place = 0;
    TEST_CHECK(blk_large_show(self.large, 2000, &place) == BLK_OK);
    blk_result result = BLK_OK;
    for (uint32_t round = 0; result == BLK_OK; round += 1) {
        uint64_t start = 0;
        uint64_t end = blk_text_end(blk_document_text(blk_large_document(self.large))).byte;
        result = blk_large_slide(self.large, &start, &end);
        TEST_CHECK(round < 100);
    }
    TEST_CHECK(result == BLK_NOTHING_TO_DO);
    const blk_large_info info = world_info(&self);
    TEST_CHECK(info.window_end - info.window_start <= 1024);
    TEST_CHECK(info.window_end - info.window_start > 900);
    world_close(&self);
}

// The window as an app leaves it: its screen has all of the document, as with one very long line.
static void slide_to_the_end(const world *self) {
    blk_result result = BLK_OK;
    for (uint32_t round = 0; result == BLK_OK; round += 1) {
        uint64_t start = 0;
        uint64_t end = blk_text_end(blk_document_text(blk_large_document(self->large))).byte;
        result = blk_large_slide(self->large, &start, &end);
        TEST_CHECK(round < 1000);
    }
    TEST_CHECK(result == BLK_NOTHING_TO_DO);
}

static blk_result paste(const world *self, uint64_t place, const uint8_t *text, uint64_t bytes) {
    const blk_edit edit = {.start = place, .end = place, .text = text, .text_bytes = bytes};
    const blk_command command = {.size = sizeof(command), .edits = &edit, .count = 1};
    TEST_CHECK(blk_document_edit(blk_large_document(self->large), &command, NULL) == BLK_OK);
    return blk_large_edited(self->large, 0);
}

static void copy_is(const world *self, const uint8_t *text, uint32_t bytes) {
    static uint8_t copied[WORLD_FILE_MAX];
    uint64_t all = 0;
    TEST_CHECK(blk_large_copy(self->large, 0, copied, sizeof(copied), &all) == BLK_OK);
    TEST_CHECK(all == bytes);
    TEST_CHECK(memcmp(copied, text, bytes) == 0);
}

// Pages that fill twice the window to the last byte, and an edit at its start, in its middle and at
// its end.
static void a_full_window_is_edited(void) {
    static world self;
    static uint8_t text[1000];
    static uint8_t expected[WORLD_FILE_MAX];
    memset(text, 'P', sizeof(text));
    const uint32_t sizes[] = {1, 63, 300, 900};
    for (uint32_t size = 0; size < sizeof(sizes) / sizeof(sizes[0]); size += 1) {
        for (uint32_t part = 0; part <= 2; part += 1) {
            file_set(&self, "x", 4096);
            world_open(&self, 64, 512);
            uint64_t place = 0;
            TEST_CHECK(blk_large_show(self.large, 2048, &place) == BLK_OK);
            slide_to_the_end(&self);
            const blk_large_info info = world_info(&self);
            const uint32_t bytes = (uint32_t)(info.window_end - info.window_start);
            TEST_CHECK(bytes == 1024);
            place = (uint64_t)bytes * part / 2U;
            TEST_CHECK(paste(&self, place, text, sizes[size]) == BLK_OK);
            const uint32_t at = (uint32_t)(info.window_start + place);
            memcpy(expected, self.file, at);
            memcpy(&expected[at], text, sizes[size]);
            memcpy(&expected[at + sizes[size]], &self.file[at], self.file_bytes - at);
            copy_is(&self, expected, self.file_bytes + sizes[size]);
            const blk_large_info after = world_info(&self);
            TEST_CHECK(after.window_end - after.window_start <= 1024);
            TEST_CHECK(after.window_start <= at && at + sizes[size] <= after.window_end);
            blk_large_undone undone = {.size = sizeof(undone)};
            TEST_CHECK(blk_large_undo(self.large, 0, &undone) == BLK_OK);
            copy_is(&self, self.file, self.file_bytes);
            world_close(&self);
        }
    }
}

static void a_file_that_is_shorter(void) {
    static world self;
    file_set(&self, "0123456789\n", 100);
    world_open(&self, 64, 256);
    uint64_t place = 0;
    TEST_CHECK(blk_large_show(self.large, 0, &place) == BLK_OK);
    self.file_bytes = 500;
    TEST_CHECK(blk_large_show(self.large, 900, &place) == BLK_LARGE_CHANGED);
    // What was read is still there.
    TEST_CHECK(world_info(&self).window_start == 0);
    world_close(&self);
}

static void a_page_with_other_bytes(void) {
    static world self;
    file_set(&self, "0123456789\n", 100);
    world_open(&self, 64, 256);
    uint64_t place = 0;
    TEST_CHECK(blk_large_count_run(self.large, 100) == BLK_OK);
    TEST_CHECK(blk_large_count_run(self.large, 100) == BLK_NOTHING_TO_DO);
    self.file[905] = 'x';
    TEST_CHECK(blk_large_show(self.large, 0, &place) == BLK_OK);
    TEST_CHECK(blk_large_show(self.large, 900, &place) == BLK_LARGE_CHANGED);
    world_close(&self);
}

int main(void) {
    static const test_case cases[] = {
        TEST_CASE(random_actions_equal_the_model),
        TEST_CASE(more_actions_equal_the_model),
        TEST_CASE(other_actions_equal_the_model),
        TEST_CASE(the_last_actions_equal_the_model),
        TEST_CASE(a_screen_as_large_as_the_window),
        TEST_CASE(a_full_window_is_edited),
        TEST_CASE(a_file_that_is_shorter),
        TEST_CASE(a_page_with_other_bytes),
    };
    return test_run(cases, sizeof(cases) / sizeof(cases[0]));
}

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
        TEST_CASE(a_file_that_is_shorter),
        TEST_CASE(a_page_with_other_bytes),
    };
    return test_run(cases, sizeof(cases) / sizeof(cases[0]));
}

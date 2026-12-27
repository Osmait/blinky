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

// The proportions of the usual options: one window more than what a document needs. No app has a
// snapshot here, so nothing says that one holds the memory.
static void open_usual(world *self) {
    file_set(self, "abcdefghijklmno\n", 2500);
    self->undo_text = 1U << 16U;
    self->more = 4096;
    world_open(self, 256, 4096);
}

static void pasting_and_undoing_does_not_end(void) {
    static world self;
    static uint8_t text[8192];
    memset(text, 'P', sizeof(text));
    for (uint32_t bytes = 1024; bytes <= 6144; bytes += 1024) {
        open_usual(&self);
        for (uint32_t round = 0; round < 60; round += 1) {
            uint64_t place = 0;
            TEST_CHECK(blk_large_show(self.large, 8000U + (400U * (round % 7U)), &place) == BLK_OK);
            TEST_CHECK(paste(&self, place, text, bytes) == BLK_OK);
            blk_large_undone undone = {.size = sizeof(undone), .is_more = 1};
            while (undone.is_more != 0) {
                TEST_CHECK(blk_large_undo(self.large, 0, &undone) == BLK_OK);
            }
        }
        copy_is(&self, self.file, self.file_bytes);
        world_close(&self);
    }
}

// All the window is selected, and what is pasted is too long. The text of before and the new one
// have all the memory of the document, so nothing else fits in it.
static blk_result paste_over_all(world *self, uint32_t bytes) {
    static uint8_t text[1U << 15U];
    TEST_CHECK(bytes <= sizeof(text));
    memset(text, 'P', sizeof(text));
    blk_document *document = blk_large_document(self->large);
    const blk_edit edit = {
        .end = blk_text_end(blk_document_text(document)).byte, .text = text, .text_bytes = bytes};
    const blk_command command = {
        .size = sizeof(command), .flags = BLK_COMMAND_FORGETS, .edits = &edit, .count = 1};
    return blk_document_edit(document, &command, NULL);
}

// What happens while the pages of before come back.
typedef enum meanwhile { NOTHING, WAITS, WRITES, IS_REPLACED, MEANWHILE_COUNT } meanwhile;

// Says whether the file is another one.
static bool put_back(world *self, meanwhile what) {
    static const uint8_t letter = 'q';
    if (what != NOTHING) self->waits = 3;
    blk_result result = blk_large_edited(self->large, 0);
    if (what == NOTHING || self->waits == 3) {
        TEST_CHECK(result == BLK_LIMIT_REACHED);
        self->waits = 0;
        return false;
    }
    TEST_CHECK(result == BLK_LARGE_WAITS);
    if (what == IS_REPLACED) {
        self->waits = 0;
        self->file_bytes = 9000;
        memset(self->file, 'z', self->file_bytes);
        TEST_CHECK(blk_large_file_set(self->large, 9000, BLK_LARGE_IS_REPLACED) == BLK_OK);
        return true;
    }
    if (what == WRITES) {
        const blk_edit edit = {.text = &letter, .text_bytes = 1};
        const blk_command command = {.size = sizeof(command), .edits = &edit, .count = 1};
        TEST_CHECK(blk_document_edit(blk_large_document(self->large), &command, NULL) == BLK_OK);
    }
    while (result == BLK_LARGE_WAITS) result = blk_large_edited(self->large, 0);
    TEST_CHECK(result == BLK_LIMIT_REACHED);
    return false;
}

// Says whether the window had to be empty for a moment.
static bool paste_and_put_back(uint32_t bytes, meanwhile what) {
    static world self;
    static uint8_t before[WORLD_TEXT_MAX];
    static uint8_t after[WORLD_TEXT_MAX];
    open_usual(&self);
    uint64_t place = 0;
    TEST_CHECK(blk_large_show(self.large, 8000, &place) == BLK_OK);
    slide_to_the_end(&self);
    const uint32_t count = world_document(&self, before);
    const uint32_t reads = self.reads;
    if (paste_over_all(&self, bytes) == BLK_OK) {
        if (!put_back(&self, what)) {
            TEST_CHECK(world_document(&self, after) == count);
            TEST_CHECK(memcmp(before, after, count) == 0);
        }
        TEST_CHECK(blk_large_edited(self.large, 0) == BLK_NOTHING_TO_DO);
    }
    const bool is_emptied = self.reads > reads;
    copy_is(&self, self.file, self.file_bytes);
    TEST_CHECK(blk_large_show(self.large, 300, &place) == BLK_OK);
    world_close(&self);
    return is_emptied;
}

static void a_paste_over_a_full_window_is_put_back(void) {
    for (uint32_t what = 0; what < MEANWHILE_COUNT; what += 1) {
        uint32_t emptied = 0;
        for (uint32_t bytes = 8200; bytes <= 20000; bytes += 400) {
            emptied += paste_and_put_back(bytes, (meanwhile)what);
        }
        TEST_CHECK(emptied > 0);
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
        TEST_CASE(pasting_and_undoing_does_not_end),
        TEST_CASE(a_paste_over_a_full_window_is_put_back),
        TEST_CASE(a_file_that_is_shorter),
        TEST_CASE(a_page_with_other_bytes),
    };
    return test_run(cases, sizeof(cases) / sizeof(cases[0]));
}

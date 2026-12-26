// Undo and redo of a file that changed in between: it was saved, or it grew.
#define BLK_UNSTABLE
#include "blinky.h"
#include "blinky_large.h"
#include "large/world.h"
#include "test.h"

#include <stdint.h>
#include <string.h>

static world self;
static uint8_t copied[WORLD_FILE_MAX];

static void add(const char *text) {
    memcpy(&self.file[self.file_bytes], text, strlen(text));
    self.file_bytes += (uint32_t)strlen(text);
}

// Pages of 16 bytes and a window of 64.
static void open_with(const char *text) {
    self = (world){.file_bytes = 0};
    add(text);
    world_open(&self, 16, 64);
}

static uint64_t show(uint64_t byte) {
    uint64_t place = 0;
    TEST_CHECK(blk_large_show(self.large, byte, &place) == BLK_OK);
    return place;
}

static void put(uint64_t start, uint64_t end, const char *text) {
    const blk_edit edit = {
        .start = start, .end = end, .text = (const uint8_t *)text, .text_bytes = strlen(text)};
    const blk_command command = {.size = sizeof(command), .edits = &edit, .count = 1};
    TEST_CHECK(blk_document_edit(blk_large_document(self.large), &command, NULL) == BLK_OK);
    TEST_CHECK(blk_large_edited(self.large, 0) == BLK_OK);
}

static void erase(uint64_t start, uint64_t end) {
    blk_large_erased erased = {.size = sizeof(erased), .start = start, .end = end};
    blk_result result = BLK_OK;
    while (result == BLK_OK) result = blk_large_erase(self.large, &erased);
    TEST_CHECK(result == BLK_NOTHING_TO_DO);
}

static uint32_t copy(void) {
    uint64_t bytes = 0;
    TEST_CHECK(blk_large_copy(self.large, 0, copied, sizeof(copied), &bytes) == BLK_OK);
    TEST_CHECK(bytes == world_info(&self).bytes);
    return (uint32_t)bytes;
}

static void copy_is(const char *text) {
    TEST_CHECK(copy() == strlen(text));
    TEST_CHECK(memcmp(copied, text, strlen(text)) == 0);
}

static void save(void) {
    const uint64_t edits = world_info(&self).edits;
    self.file_bytes = copy();
    memcpy(self.file, copied, self.file_bytes);
    TEST_CHECK(blk_large_saved(self.large, edits) == BLK_OK);
}

static void grow(const char *text) {
    add(text);
    TEST_CHECK(blk_large_file_set(self.large, self.file_bytes, 0) == BLK_OK);
}

static void undo(uint32_t is_redo) {
    blk_large_undone undone = {.size = sizeof(undone), .is_more = 1};
    while (undone.is_more != 0) {
        TEST_CHECK(blk_large_undo(self.large, is_redo, &undone) == BLK_OK);
    }
}

// What is pasted takes several pages, which are one for undo. A place in the last ones is found by
// the text of the ones before them, that has no `\r`.
static void a_place_after_lines_that_end_with_a_return(void) {
#define LINES "one\r\ntwo\r\n3\r\nfour\r\n5\r\n"
#define MANY LINES LINES LINES LINES LINES
#define TEXT "one\ntwo\n3\nfour\n5\n"
#define PASTED TEXT TEXT TEXT TEXT TEXT
    static const char all[] = MANY MANY MANY;
    const uint32_t bytes = sizeof(all) - 1U;
    // It is shorter than the window, so it is deleted as text and not by whole pages.
    for (uint32_t start = bytes - 60U; start < bytes; start += 1) {
        if (all[start - 1U] != '\n') continue;
        open_with(MANY MANY);
        const uint64_t end = show(self.file_bytes);
        put(end, end, PASTED);
        copy_is(all);
        save();
        (void)show(0);
        erase(start, bytes);
        // Nobody reads anything between growing and undoing.
        grow("more\r\n");
        undo(0);
        copy_is(MANY MANY MANY "more\r\n");
        undo(1);
        TEST_CHECK(copy() == start + 6U);
        undo(0);
        undo(0);
        copy_is(MANY MANY "more\r\n");
        world_close(&self);
    }
}

int main(void) {
    static const test_case cases[] = {
        TEST_CASE(a_place_after_lines_that_end_with_a_return),
    };
    return test_run(cases, sizeof(cases) / sizeof(cases[0]));
}

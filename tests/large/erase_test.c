// Deleting a range that is longer than the window.
#define BLK_UNSTABLE
#include "blinky.h"
#include "blinky_large.h"
#include "large/world.h"
#include "test.h"

#include <stdint.h>
#include <string.h>

#define LINE_BYTES 8U
#define LINES 250U
#define FILE_BYTES 2000U

static world self;
static uint8_t saved[WORLD_TEXT_MAX];

// Lines of eight bytes with their number, in pages of 16 bytes and a window of 64.
static void open_lines(void) {
    self = (world){.file_bytes = FILE_BYTES};
    for (uint32_t line = 0; line < LINES; line += 1) {
        uint8_t *to = &self.file[(size_t)line * LINE_BYTES];
        static const uint8_t shape[LINE_BYTES] = {'l', 'i', 'n', 'e', '0', '0', '0', '\n'};
        memcpy(to, shape, LINE_BYTES);
        to[4] = (uint8_t)('0' + (line / 100U));
        to[5] = (uint8_t)('0' + ((line / 10U) % 10U));
        to[6] = (uint8_t)('0' + (line % 10U));
    }
    world_open(&self, 16, 64);
}

static void open_bytes(const char *text, uint32_t bytes) {
    self = (world){.file_bytes = bytes};
    memcpy(self.file, text, bytes);
    world_open(&self, 16, 64);
}

static uint32_t save(void) {
    uint32_t done = 0;
    uint64_t copied = 1;
    while (copied > 0) {
        TEST_CHECK(blk_large_copy(self.large, done, &saved[done], 1000, &copied) == BLK_OK);
        done += (uint32_t)copied;
    }
    TEST_CHECK(done == world_info(&self).bytes);
    return done;
}

// What is saved is the file without a range.
static void saved_is_without(uint32_t start, uint32_t end) {
    const uint32_t bytes = save();
    TEST_CHECK(bytes == self.file_bytes - (end - start));
    TEST_CHECK(memcmp(saved, self.file, start) == 0);
    TEST_CHECK(memcmp(&saved[start], &self.file[end], self.file_bytes - end) == 0);
}

static blk_large_erased erase(uint64_t start, uint64_t end, blk_result expected) {
    blk_large_erased erased = {.size = sizeof(erased), .start = start, .end = end};
    blk_result result = BLK_OK;
    for (uint32_t call = 0; result == BLK_OK || result == BLK_LARGE_WAITS; call += 1) {
        TEST_CHECK(call < 1000);
        result = blk_large_erase(self.large, &erased);
    }
    TEST_CHECK(result == expected);
    return erased;
}

static void undo_all_of_a_step(uint32_t is_redo) {
    blk_large_undone undone = {.size = sizeof(undone), .is_more = 1};
    while (undone.is_more != 0) {
        TEST_CHECK(blk_large_undo(self.large, is_redo, &undone) == BLK_OK);
    }
}

static void a_long_range_is_one_step(void) {
    open_lines();
    const blk_large_erased erased = erase(100, 1900, BLK_NOTHING_TO_DO);
    TEST_CHECK(erased.has_changed == 1);
    TEST_CHECK(erased.start == 100 && erased.end == 100);
    saved_is_without(100, 1900);
    undo_all_of_a_step(0);
    TEST_CHECK(world_info(&self).can_undo == 0);
    saved_is_without(0, 0);
    undo_all_of_a_step(1);
    TEST_CHECK(world_info(&self).can_redo == 0);
    saved_is_without(100, 1900);
    world_close(&self);
}

static void pages_that_go_away_whole_are_not_read(void) {
    open_lines();
    (void)erase(8, 1992, BLK_NOTHING_TO_DO);
    TEST_CHECK(self.reads < 16); // There are 125 pages.
    saved_is_without(8, 1992);
    world_close(&self);
}

static void a_source_that_makes_it_wait(void) {
    open_lines();
    self.waits_every = 2;
    (void)erase(100, 1900, BLK_NOTHING_TO_DO);
    self.waits_every = 0;
    saved_is_without(100, 1900);
    world_close(&self);
}

static void all_of_the_file(void) {
    open_lines();
    (void)erase(0, FILE_BYTES, BLK_NOTHING_TO_DO);
    TEST_CHECK(world_info(&self).bytes == 0);
    uint64_t place = 1;
    TEST_CHECK(blk_large_show(self.large, 0, &place) == BLK_OK);
    TEST_CHECK(place == 0);
    // Something new may be written, and all of it undone.
    const blk_edit edit = {.text = (const uint8_t *)"new", .text_bytes = 3};
    const blk_command command = {.size = sizeof(command), .edits = &edit, .count = 1};
    TEST_CHECK(blk_document_edit(blk_large_document(self.large), &command, NULL) == BLK_OK);
    TEST_CHECK(blk_large_edited(self.large, 0) == BLK_OK);
    TEST_CHECK(save() == 3);
    TEST_CHECK(memcmp(saved, "new", 3) == 0);
    undo_all_of_a_step(0);
    TEST_CHECK(world_info(&self).bytes == 0);
    undo_all_of_a_step(0);
    saved_is_without(0, 0);
    world_close(&self);
}

static void a_file_that_grows_after_all_of_it_came_back(void) {
    open_lines();
    self.file[FILE_BYTES - 1U] = '\r';
    (void)erase(0, FILE_BYTES, BLK_NOTHING_TO_DO);
    undo_all_of_a_step(0);
    // The new byte ends the line break that was at the end.
    self.file[FILE_BYTES] = '\n';
    self.file_bytes += 1U;
    TEST_CHECK(blk_large_file_set(self.large, self.file_bytes, 0) == BLK_OK);
    while (blk_large_count_run(self.large, 100) == BLK_OK) continue;
    TEST_CHECK(world_info(&self).counted_bytes == FILE_BYTES + 1U);
    TEST_CHECK(world_info(&self).lines == LINES + 1U);
    saved_is_without(0, 0);
    world_close(&self);
}

static void a_line_break_that_loses_its_page_stays(void) {
    // The first page ends with a `\r` alone, and what comes after the range starts with a `\n`.
    char text[161];
    memset(text, 'a', sizeof(text));
    text[15] = '\r';
    text[144] = '\n';
    open_bytes(text, 160);
    (void)erase(16, 144, BLK_NOTHING_TO_DO);
    const uint32_t bytes = save();
    uint8_t shown[WORLD_TEXT_MAX];
    TEST_CHECK(world_text(saved, bytes, shown) == 32);
    TEST_CHECK(memcmp(shown, "aaaaaaaaaaaaaaa\n\naaaaaaaaaaaaaaa", 32) == 0);
    world_close(&self);
}

static void bytes_that_are_not_letters(void) {
    open_lines();
    self.file[1000] = 0xFFU;
    // The end is in the middle of its page, so nothing is done.
    const blk_large_erased erased = erase(100, 1003, BLK_LARGE_NOT_UTF8);
    TEST_CHECK(erased.has_changed == 0);
    TEST_CHECK(erased.start == 100 && erased.end == 1003);
    TEST_CHECK(world_info(&self).can_undo == 0);
    saved_is_without(0, 0);
    // With all of its page it can go away.
    (void)erase(100, 1900, BLK_NOTHING_TO_DO);
    saved_is_without(100, 1900);
    world_close(&self);
}

static void after_saving_the_pages_are_gone(void) {
    open_lines();
    (void)erase(100, 1900, BLK_NOTHING_TO_DO);
    const uint32_t bytes = save();
    memcpy(self.file, saved, bytes);
    self.file_bytes = bytes;
    TEST_CHECK(blk_large_saved(self.large, world_info(&self).edits) == BLK_OK);
    TEST_CHECK(world_info(&self).can_undo == 0);
    saved_is_without(0, 0);
    // And they may be deleted again in the new file.
    (void)erase(10, 190, BLK_NOTHING_TO_DO);
    saved_is_without(10, 190);
    undo_all_of_a_step(0);
    saved_is_without(0, 0);
    world_close(&self);
}

static void another_file_after_deleting(void) {
    open_lines();
    (void)erase(100, 1900, BLK_NOTHING_TO_DO);
    // The bytes are others, and the pages at both sides of the hole keep to theirs.
    memset(self.file, '\n', FILE_BYTES);
    TEST_CHECK(blk_large_file_set(self.large, FILE_BYTES, BLK_LARGE_IS_REPLACED) == BLK_OK);
    TEST_CHECK(blk_large_file_set(self.large, FILE_BYTES, BLK_LARGE_IS_REPLACED) == BLK_OK);
    TEST_CHECK(save() < FILE_BYTES);
    while (blk_large_count_run(self.large, 100) == BLK_OK) continue;
    TEST_CHECK(world_info(&self).counted_bytes == world_info(&self).bytes);
    world_close(&self);
}

static void a_shorter_file_after_deleting_its_start(void) {
    open_lines();
    (void)erase(0, 1600, BLK_NOTHING_TO_DO);
    const uint32_t bytes = save();
    TEST_CHECK(bytes == 400);
    // Nothing of what is left has bytes in the new file, and what comes later is added.
    self.file_bytes = 584;
    TEST_CHECK(blk_large_file_set(self.large, 584, BLK_LARGE_IS_REPLACED) == BLK_OK);
    TEST_CHECK(save() == 0);
    self.file_bytes = 592;
    TEST_CHECK(blk_large_file_set(self.large, 592, 0) == BLK_OK);
    TEST_CHECK(save() == 8);
    TEST_CHECK(memcmp(saved, "line073\n", 8) == 0);
    world_close(&self);
}

static void mistakes_of_the_app(void) {
    open_lines();
    blk_large_erased erased = {.size = sizeof(erased), .start = 10, .end = 9};
    TEST_CHECK(blk_large_erase(self.large, &erased) == BLK_INVALID);
    erased = (blk_large_erased){.size = sizeof(erased), .end = FILE_BYTES + 1U};
    TEST_CHECK(blk_large_erase(self.large, &erased) == BLK_INVALID);
    erased = (blk_large_erased){.size = sizeof(erased), .start = 9, .end = 9};
    TEST_CHECK(blk_large_erase(self.large, &erased) == BLK_NOTHING_TO_DO);
    TEST_CHECK(erased.has_changed == 0);
    TEST_CHECK(world_info(&self).can_undo == 0);
    world_close(&self);
}

int main(void) {
    static const test_case cases[] = {
        TEST_CASE(a_long_range_is_one_step),
        TEST_CASE(pages_that_go_away_whole_are_not_read),
        TEST_CASE(a_source_that_makes_it_wait),
        TEST_CASE(all_of_the_file),
        TEST_CASE(a_file_that_grows_after_all_of_it_came_back),
        TEST_CASE(a_line_break_that_loses_its_page_stays),
        TEST_CASE(bytes_that_are_not_letters),
        TEST_CASE(after_saving_the_pages_are_gone),
        TEST_CASE(another_file_after_deleting),
        TEST_CASE(a_shorter_file_after_deleting_its_start),
        TEST_CASE(mistakes_of_the_app),
    };
    return test_run(cases, sizeof(cases) / sizeof(cases[0]));
}

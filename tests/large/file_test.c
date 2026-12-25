// The file is saved, it grows as a log does, and somebody else changes it.
#define BLK_UNSTABLE
#include "blinky.h"
#include "blinky_large.h"
#include "large/world.h"
#include "test.h"

#include <stdint.h>
#include <string.h>

static world self;

static void file_is(const char *text, uint32_t bytes) {
    self.file_bytes = bytes;
    memcpy(self.file, text, bytes);
}

#define FILE_IS(text) file_is(text, sizeof(text) - 1U)

static void open_with(const char *text) {
    self = (world){.reads = 0};
    file_is(text, (uint32_t)strlen(text));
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

static void insert(uint64_t place, const char *text) {
    put(place, place, text);
}

static void document_ends_with(const char *text) {
    static uint8_t shown[WORLD_TEXT_MAX];
    const uint32_t bytes = world_document(&self, shown);
    const uint32_t expected = (uint32_t)strlen(text);
    TEST_CHECK(bytes >= expected);
    TEST_CHECK(memcmp(&shown[bytes - expected], text, expected) == 0);
}

static void save(void) {
    uint8_t saved[256];
    uint64_t copied = 0;
    const blk_large_info info = world_info(&self);
    TEST_CHECK(blk_large_copy(self.large, 0, saved, sizeof(saved), &copied) == BLK_OK);
    TEST_CHECK(copied == info.bytes);
    memcpy(self.file, saved, (size_t)copied);
    self.file_bytes = (uint32_t)copied;
    TEST_CHECK(blk_large_saved(self.large, info.edits) == BLK_OK);
}

static void after_saving_undo_goes_on(void) {
    open_with("a first line\nand a second one\nand a third one\n");
    const uint64_t left = world_info(&self).edited_bytes_left;
    insert(show(13), "NEW ");
    insert(show(38), "MORE ");
    save();
    TEST_CHECK(world_info(&self).edited_bytes_left == left);
    static const char expected[] = "a first line\nNEW and a second one\nand MORE a third one\n";
    TEST_CHECK(self.file_bytes == sizeof(expected) - 1U);
    TEST_CHECK(memcmp(self.file, expected, self.file_bytes) == 0);
    // What was edited while the app was writing is not in the file.
    const uint64_t edits = world_info(&self).edits;
    insert(show(0), "x");
    TEST_CHECK(blk_large_saved(self.large, edits) == BLK_LARGE_CHANGED);
    blk_large_undone undone = {.size = sizeof(undone)};
    for (uint32_t step = 0; step < 3; step += 1) {
        TEST_CHECK(blk_large_undo(self.large, 0, &undone) == BLK_OK);
    }
    TEST_CHECK(blk_large_undo(self.large, 0, &undone) == BLK_NOTHING_TO_DO);
    save();
    TEST_CHECK(self.file_bytes == 46);
    TEST_CHECK(memcmp(self.file, "a first line\nand a second one\nand a third one\n", 46) == 0);
    world_close(&self);
}

static void a_log_grows(void) {
    open_with("one\ntwo\nthree\nfou");
    const uint64_t place = show(14);
    FILE_IS("one\ntwo\nthree\nfour\nfive\nsix\nseven\neight\nnine\nten\n");
    // While it cannot be read, nothing changes, and the app tries again.
    self.waits = 1;
    TEST_CHECK(blk_large_file_set(self.large, self.file_bytes, 0) == BLK_LARGE_WAITS);
    TEST_CHECK(world_info(&self).bytes == 17);
    document_ends_with("three\nfou");
    TEST_CHECK(blk_large_file_set(self.large, self.file_bytes, 0) == BLK_OK);
    TEST_CHECK(blk_large_file_set(self.large, self.file_bytes, 0) == BLK_NOTHING_TO_DO);
    TEST_CHECK(world_info(&self).bytes == 49);
    uint64_t line_start = 0;
    uint64_t line_end = 0;
    const blk_text *text = blk_document_text(blk_large_document(self.large));
    TEST_CHECK(blk_text_line(text, 3, &line_start, &line_end) == BLK_OK);
    TEST_CHECK(line_start == place);
    (void)show(49);
    document_ends_with("nine\nten\n");
    TEST_CHECK(blk_large_file_set(self.large, 100000, 0) == BLK_LIMIT_REACHED);
    TEST_CHECK(world_info(&self).bytes == 49);
    world_close(&self);
}

static void after_an_edit_at_its_end_it_grows_too(void) {
    open_with("one\ntwo\n");
    insert(show(8), "mine\n");
    FILE_IS("one\ntwo\nthree\n");
    TEST_CHECK(blk_large_file_set(self.large, self.file_bytes, 0) == BLK_OK);
    (void)show(18);
    document_ends_with("one\ntwo\nmine\nthree\n");
    world_close(&self);
}

// Six pages of 16 bytes: what is longer than the window is deleted by pages, and not as text.
#define TWO_LINES "0123456789abcde\r0123456789abcde\r"
#define LONG_LINES TWO_LINES TWO_LINES TWO_LINES

static void erase_to(uint64_t end) {
    blk_large_erased erased = {.size = sizeof(erased), .start = 0, .end = end};
    blk_result result = BLK_OK;
    while (result == BLK_OK) result = blk_large_erase(self.large, &erased);
    TEST_CHECK(result == BLK_NOTHING_TO_DO);
}

static void erase_all(void) {
    erase_to(world_info(&self).bytes);
    TEST_CHECK(world_info(&self).bytes == 0);
}

static void undo_all(uint32_t is_redo) {
    blk_large_undone undone = {.size = sizeof(undone)};
    while (blk_large_undo(self.large, is_redo, &undone) == BLK_OK) {
    }
    const blk_large_info info = world_info(&self);
    TEST_CHECK((is_redo != 0 ? info.can_redo : info.can_undo) == 0);
}

static void erase_all_and_undo(const char *typed) {
    erase_all();
    if (typed[0] != '\0') insert(show(0), typed);
    undo_all(0);
    TEST_CHECK(world_info(&self).bytes == self.file_bytes);
}

// A `\r` that was the last byte, and the `\n` that comes after it, are one line break.
static void grows_after_a_return(uint64_t shown) {
    (void)show(shown);
    FILE_IS(LONG_LINES "\nx");
    TEST_CHECK(blk_large_file_set(self.large, self.file_bytes, 0) == BLK_OK);
    while (blk_large_count_run(self.large, 8) == BLK_OK) {
    }
    const blk_large_info info = world_info(&self);
    TEST_CHECK(info.counted_bytes == info.bytes);
    TEST_CHECK(info.lines == 7);
    (void)show(info.bytes);
    document_ends_with("0123456789abcde\nx");
    world_close(&self);
}

static void after_undoing_that_all_was_deleted_it_grows(void) {
    open_with(LONG_LINES);
    erase_all_and_undo("");
    grows_after_a_return(0);
    // What was typed there took several pages, and nothing is left in them.
    open_with(LONG_LINES);
    erase_all_and_undo("a text that takes more than one page of 16 bytes");
    grows_after_a_return(96);
}

static void after_undoing_and_saving_it_grows(void) {
    open_with(LONG_LINES);
    erase_all_and_undo("something");
    save();
    grows_after_a_return(0);
}

// The last line of the file ends with a `\r`, and what is after it now may start with a `\n`.
static void after_growing_without_text_undo_keeps_the_lines(void) {
    open_with(LONG_LINES);
    erase_all();
    FILE_IS(LONG_LINES "xmore");
    TEST_CHECK(blk_large_file_set(self.large, self.file_bytes, 0) == BLK_OK);
    undo_all(0);
    undo_all(1);
    TEST_CHECK(world_info(&self).bytes == 5);
    undo_all(0);
    const uint64_t end = show(world_info(&self).bytes);
    document_ends_with("0123456789abcde\nxmore");
    put(end - 5U, end - 4U, "\n");
    document_ends_with("0123456789abcde\n\nmore");
    save();
    // Two line breaks in the file too, and not a `\r\n`.
    TEST_CHECK(memcmp(&self.file[self.file_bytes - 8U], "e\r\n\nmore", 8) == 0);
    world_close(&self);
}

static void after_its_end_was_deleted_for_good_it_grows(void) {
    open_with(LONG_LINES);
    blk_large_erased erased = {.size = sizeof(erased), .start = 16, .end = 96};
    while (blk_large_erase(self.large, &erased) == BLK_OK) {
    }
    TEST_CHECK(world_info(&self).bytes == 17);
    // Another file: what was deleted cannot come back, and its place in the file is still there.
    TEST_CHECK(blk_large_file_set(self.large, 96, BLK_LARGE_IS_REPLACED) == BLK_OK);
    TEST_CHECK(world_info(&self).can_undo == 0);
    (void)show(0);
    while (blk_large_count_run(self.large, 8) == BLK_OK) {
    }
    const uint64_t bytes = world_info(&self).bytes;
    FILE_IS(LONG_LINES "\nmore");
    self.waits = 1;
    TEST_CHECK(blk_large_file_set(self.large, self.file_bytes, 0) == BLK_LARGE_WAITS);
    TEST_CHECK(world_info(&self).bytes == bytes);
    TEST_CHECK(blk_large_file_set(self.large, self.file_bytes, 0) == BLK_OK);
    (void)show(world_info(&self).bytes);
    while (blk_large_count_run(self.large, 8) == BLK_OK) {
    }
    TEST_CHECK(world_info(&self).lines == 3);
    document_ends_with("0123456789abcde\n\nmore");
    save();
    TEST_CHECK(memcmp(self.file, "0123456789abcde\r\n\nmore", 22) == 0);
    world_close(&self);
}

static void after_its_start_was_deleted_for_good_it_is_edited(void) {
    // The first page that is left starts just after a `\r` of the file, and nothing is before it.
    open_with(LONG_LINES);
    erase_to(80);
    TEST_CHECK(blk_large_file_set(self.large, 96, BLK_LARGE_IS_REPLACED) == BLK_OK);
    (void)show(0);
    document_ends_with("0123456789abcde\n");
    put(0, 1, "\nx");
    save();
    TEST_CHECK(self.file_bytes == 17);
    TEST_CHECK(memcmp(self.file, "\nx123456789abcde", 16) == 0);
    world_close(&self);
}

static void the_first_page_of_the_window_goes_without_reading(void) {
    // The next one has two kinds of line break, so a place inside of it is known after reading it.
    open_with("0123456789abcdefone\rtwo\nthree 45");
    (void)show(20);
    (void)show(0);
    document_ends_with("0123456789abcdefone\ntwo\nthree 45");
    self.waits = 1;
    erase_to(16);
    TEST_CHECK(self.waits == 1);
    document_ends_with("one\ntwo\nthree 45");
    self.waits = 0;
    world_close(&self);
}

static void after_growing_twice_a_page_goes_away_again(void) {
    // The last page cannot be edited, so it goes away whole, and by itself.
    open_with(TWO_LINES TWO_LINES "0123456789abcde\r0123456789abc\x80\r\r");
    const uint32_t bytes = self.file_bytes;
    erase_to(bytes - 16U);
    erase_all();
    undo_all(0);
    undo_all(1);
    (void)show(0);
    memcpy(&self.file[bytes], "more", 4);
    self.file_bytes = bytes + 4U;
    TEST_CHECK(blk_large_file_set(self.large, self.file_bytes, 0) == BLK_OK);
    undo_all(0);
    undo_all(1);
    TEST_CHECK(world_info(&self).bytes == 4);
    undo_all(0);
    (void)show(world_info(&self).bytes);
    document_ends_with("0123456789abc\xEF\xBF\xBD\n\nmore");
    world_close(&self);
}

static void another_file_in_its_place(void) {
    open_with("0123456789abcdef0123456789abcdef0123456789abcdef0123456789abcdef");
    insert(show(20), "MINE");
    // It is cut, as `copytruncate` does, and what was edited is still there.
    FILE_IS("a new one\n");
    TEST_CHECK(blk_large_file_set(self.large, self.file_bytes, 0) == BLK_OK);
    const blk_large_info info = world_info(&self);
    TEST_CHECK(info.window_end == 0 && info.can_undo == 0);
    TEST_CHECK(info.bytes == 30);
    (void)show(0);
    document_ends_with("a new one\n0123MINE456789abcdef");
    // The same length, and other bytes.
    FILE_IS("another 1\n");
    TEST_CHECK(blk_large_file_set(self.large, self.file_bytes, BLK_LARGE_IS_REPLACED) == BLK_OK);
    (void)show(0);
    document_ends_with("another 1\n0123MINE456789abcdef");
    TEST_CHECK(blk_large_file_set(self.large, 5, 2) == BLK_UNSUPPORTED);
    TEST_CHECK(blk_large_file_set(self.large, UINT64_MAX, 0) == BLK_INVALID);
    world_close(&self);
}

static void an_empty_file_gets_a_mark(void) {
    open_with("");
    TEST_CHECK(show(0) == 0);
    FILE_IS("\xEF\xBB\xBF"
            "one\r\n");
    TEST_CHECK(blk_large_file_set(self.large, self.file_bytes, 0) == BLK_OK);
    document_ends_with("one\n");
    const blk_large_info info = world_info(&self);
    TEST_CHECK(info.has_mark == 1 && info.bytes == 5 && info.newline == BLK_NEWLINE_CRLF);
    world_close(&self);
}

int main(void) {
    static const test_case cases[] = {
        TEST_CASE(after_saving_undo_goes_on),
        TEST_CASE(a_log_grows),
        TEST_CASE(after_an_edit_at_its_end_it_grows_too),
        TEST_CASE(after_undoing_that_all_was_deleted_it_grows),
        TEST_CASE(after_undoing_and_saving_it_grows),
        TEST_CASE(after_growing_without_text_undo_keeps_the_lines),
        TEST_CASE(after_its_end_was_deleted_for_good_it_grows),
        TEST_CASE(after_its_start_was_deleted_for_good_it_is_edited),
        TEST_CASE(the_first_page_of_the_window_goes_without_reading),
        TEST_CASE(after_growing_twice_a_page_goes_away_again),
        TEST_CASE(another_file_in_its_place),
        TEST_CASE(an_empty_file_gets_a_mark),
    };
    return test_run(cases, sizeof(cases) / sizeof(cases[0]));
}

// Edits, undo and what would be saved, with small pages and with the ones of an app.
#define BLK_UNSTABLE
#include "blinky.h"
#include "blinky_large.h"
#include "large/world.h"
#include "test.h"
#include "text/app.h"

#include <stdint.h>
#include <string.h>

#define LONG_BYTES (3U << 20U)

static world self;

static void open_with(const char *text, uint32_t bytes) {
    self = (world){.file_bytes = bytes};
    memcpy(self.file, text, bytes);
    world_open(&self, 16, 64);
}

static uint64_t show(uint64_t byte) {
    uint64_t place = 0;
    TEST_CHECK(blk_large_show(self.large, byte, &place) == BLK_OK);
    return place;
}

static blk_result write_text(uint64_t start, uint64_t end, const char *text, uint32_t flags) {
    const blk_edit edit = {
        .start = start, .end = end, .text = (const uint8_t *)text, .text_bytes = strlen(text)};
    const blk_command command = {.size = sizeof(command), .edits = &edit, .count = 1};
    TEST_CHECK(blk_document_edit(blk_large_document(self.large), &command, NULL) == BLK_OK);
    return blk_large_edited(self.large, flags);
}

static void saved_is(const char *expected, uint32_t bytes) {
    static uint8_t saved[WORLD_TEXT_MAX];
    uint32_t done = 0;
    uint64_t copied = 1;
    while (copied > 0) {
        TEST_CHECK(blk_large_copy(self.large, done, &saved[done], 7, &copied) == BLK_OK);
        done += (uint32_t)copied;
    }
    TEST_CHECK(done == bytes);
    TEST_CHECK(memcmp(saved, expected, bytes) == 0);
}

#define OPEN(text) open_with(text, sizeof(text) - 1U)
#define SAVED_IS(text) saved_is(text, sizeof(text) - 1U)

static blk_large_undone undo(uint32_t is_redo) {
    blk_large_undone undone = {.size = sizeof(undone)};
    TEST_CHECK(blk_large_undo(self.large, is_redo, &undone) == BLK_OK);
    TEST_CHECK(undone.is_more == 0);
    return undone;
}

static void only_the_pages_with_edits_change_their_lines(void) {
    // The second page has both kinds of line ending, and the file has `\r\n` in its start.
    OPEN("0123\r\n456789\r\nab\r\ncd\nefghijkl\nmnopqr\r\nstu\nvwxyz.");
    const uint64_t place = show(18);
    TEST_CHECK(write_text(place, place, "X", 0) == BLK_OK);
    SAVED_IS("0123\r\n456789\r\nab\r\nXcd\r\nefghijkl\r\nmnopqr\r\nstu\nvwxyz.");
    const blk_large_undone undone = undo(0);
    TEST_CHECK(undone.start == undone.end);
    // The text is the old one, and that page goes on with one kind of line ending.
    SAVED_IS("0123\r\n456789\r\nab\r\ncd\r\nefghijkl\r\nmnopqr\r\nstu\nvwxyz.");
    world_close(&self);
}

// The app says it before an edit, while the document has such a page.
static void a_page_says_that_its_lines_end_in_two_ways(void) {
    OPEN("ab\r\ncd\nefghi\r\n0123456789abcdefghijklmnopqrstuvwxyz\nABCDEFGHIJKLMNOPQRSTUVWXYZ\n");
    const uint64_t place = show(0);
    TEST_CHECK(world_info(&self).newline_mixed == 1);
    TEST_CHECK(write_text(place, place, "X", 0) == BLK_OK);
    TEST_CHECK(world_info(&self).newline_mixed == 0);
    (void)undo(0);
    TEST_CHECK(world_info(&self).newline_mixed == 0);
    world_close(&self);
    OPEN("0123456789abcdefghijklmnopqrstuvwxyz\nABCDEFGHIJKLMNOPQRSTUVWXYZ\nab\r\ncd\nefghi\r\n");
    (void)show(0);
    TEST_CHECK(world_info(&self).newline_mixed == 0);
    (void)show(70);
    TEST_CHECK(world_info(&self).newline_mixed == 1);
    world_close(&self);
}

static void what_is_not_utf8_is_not_edited(void) {
    OPEN("0123456789abcdef\xFF"
         "23456789abcdefABCDEFGH");
    (void)show(0);
    TEST_CHECK(world_info(&self).has_invalid == 1);
    // In the document it is U+FFFD, which has two bytes more.
    TEST_CHECK(write_text(20, 21, "x", 0) == BLK_LARGE_NOT_UTF8);
    SAVED_IS("0123456789abcdef\xFF"
             "23456789abcdefABCDEFGH");
    TEST_CHECK(world_info(&self).edits == 0 && world_info(&self).can_undo == 0);
    // At its two ends it is of the page at the other side.
    TEST_CHECK(write_text(16, 16, "x", 0) == BLK_OK);
    const uint64_t next = show(33);
    TEST_CHECK(write_text(next, next, "y", 0) == BLK_OK);
    SAVED_IS("0123456789abcdefx\xFF"
             "23456789abcdefAyBCDEFGH");
    world_close(&self);
}

static void a_return_alone_at_the_end_of_a_page(void) {
    // Without a `\n` more, the `\r` and the new line would be one line break.
    OPEN("0123456789abcde\rABCDEFGHIJKLMNOP");
    (void)show(16);
    TEST_CHECK(write_text(16, 17, "\n", 0) == BLK_OK);
    SAVED_IS("0123456789abcde\r\n\nBCDEFGHIJKLMNOP");
    TEST_CHECK(world_info(&self).bytes == 33);
    (void)undo(0);
    SAVED_IS("0123456789abcde\r\nABCDEFGHIJKLMNOP");
    world_close(&self);
}

static void a_word_is_a_step_of_undo(void) {
    OPEN("0123456789abcdefABCDEFGH");
    (void)show(0);
    static const char *const letters[] = {"o", "n", "e", " ", "t", "w", "o"};
    for (uint32_t index = 0; index < 7; index += 1) {
        TEST_CHECK(write_text(5U + index, 5U + index, letters[index], 0) == BLK_OK);
    }
    (void)undo(0);
    SAVED_IS("01234one 56789abcdefABCDEFGH");
    (void)undo(0);
    SAVED_IS("0123456789abcdefABCDEFGH");
    const blk_large_undone redone = undo(1);
    TEST_CHECK(redone.start == 8 && redone.end == 9);
    // One letter at a time to the left is one step too.
    for (uint32_t index = 9; index > 5; index -= 1) {
        TEST_CHECK(write_text(index - 1U, index, "", 0) == BLK_OK);
    }
    SAVED_IS("0123456789abcdefABCDEFGH");
    (void)undo(0);
    SAVED_IS("01234one 56789abcdefABCDEFGH");
    TEST_CHECK(world_info(&self).can_redo == 1);
    // What goes on with the one before is undone with it.
    TEST_CHECK(write_text(0, 1, "a line\n", 0) == BLK_OK);
    TEST_CHECK(write_text(20, 21, "z", BLK_LARGE_CONTINUES) == BLK_OK);
    TEST_CHECK(world_info(&self).can_redo == 0);
    (void)undo(0);
    SAVED_IS("01234one 56789abcdefABCDEFGH");
    TEST_CHECK(blk_large_edited(self.large, 2) == BLK_UNSUPPORTED);
    TEST_CHECK(blk_large_edited(self.large, 0) == BLK_NOTHING_TO_DO);
    world_close(&self);
}

static void without_room_it_is_as_it_was(void) {
    self = (world){.file_bytes = 64, .blocks = 2};
    memset(self.file, 'a', 64);
    world_open(&self, 16, 64);
    (void)show(0);
    TEST_CHECK(write_text(3, 4, "b", 0) == BLK_OK);
    uint64_t place = show(20);
    TEST_CHECK(write_text(place, place + 1U, "b", 0) == BLK_OK);
    place = show(40);
    TEST_CHECK(write_text(place, place + 1U, "b", 0) == BLK_LIMIT_REACHED);
    const blk_large_info info = world_info(&self);
    TEST_CHECK(info.edits == 2 && info.can_undo == 1);
    SAVED_IS("aaabaaaaaaaaaaaaaaaabaaaaaaaaaaaaaaaaaaaaaaaaaaaaaaaaaaaaaaaaaaa");
    world_close(&self);
}

// With the limits of an app -----------------------------------------------------------------------

static uint8_t long_file[LONG_BYTES];

static blk_result long_read(
    void *context, uint64_t byte, uint8_t *buffer, uint64_t bytes, uint64_t *read_bytes) {
    TEST_CHECK(context == long_file);
    const uint64_t left = byte < LONG_BYTES ? LONG_BYTES - byte : 0;
    *read_bytes = bytes < left ? bytes : left;
    if (*read_bytes > 0) memcpy(buffer, &long_file[byte], (size_t)*read_bytes);
    return BLK_OK;
}

// An edit in each page is one step: it goes away over several calls, with the window everywhere.
static void a_step_with_an_edit_in_each_page(void) {
    for (uint32_t at = 0; at < LONG_BYTES; at += 1) {
        long_file[at] = at % 64U == 63U ? (uint8_t)'\n' : (uint8_t)('a' + (at % 26U));
    }
    self = (world){.file_bytes = 0};
    const blk_large_options options = {.size = sizeof(options),
        .allocator = app_allocator(&self.memory),
        .read = long_read,
        .read_context = long_file,
        .file_bytes = LONG_BYTES,
        .window_bytes = 1U << 18U,
        .anchors_max = 64};
    TEST_CHECK(blk_large_create(&options, &self.large) == BLK_OK);
    for (uint32_t round = 0; round < 3; round += 1) {
        for (uint32_t byte = 100; byte < LONG_BYTES; byte += 1U << 16U) {
            const uint64_t place = show(byte);
            const uint32_t flags = round + byte > 100 ? BLK_LARGE_CONTINUES : 0U;
            TEST_CHECK(write_text(place, place + 1U, "X", flags) == BLK_OK);
        }
    }
    static uint8_t saved[LONG_BYTES + 1U];
    uint64_t copied = 0;
    TEST_CHECK(blk_large_copy(self.large, 0, saved, sizeof(saved), &copied) == BLK_OK);
    TEST_CHECK(copied == LONG_BYTES && memcmp(saved, long_file, LONG_BYTES) != 0);
    blk_large_undone undone = {.size = sizeof(undone), .is_more = 1};
    uint32_t calls = 0;
    while (undone.is_more != 0) {
        TEST_CHECK(blk_large_undo(self.large, 0, &undone) == BLK_OK);
        calls += 1;
    }
    TEST_CHECK(calls > 1);
    TEST_CHECK(world_info(&self).can_undo == 0);
    TEST_CHECK(blk_large_copy(self.large, 0, saved, sizeof(saved), &copied) == BLK_OK);
    TEST_CHECK(copied == LONG_BYTES && memcmp(saved, long_file, LONG_BYTES) == 0);
    world_close(&self);
}

int main(void) {
    static const test_case cases[] = {
        TEST_CASE(only_the_pages_with_edits_change_their_lines),
        TEST_CASE(a_page_says_that_its_lines_end_in_two_ways),
        TEST_CASE(what_is_not_utf8_is_not_edited),
        TEST_CASE(a_return_alone_at_the_end_of_a_page),
        TEST_CASE(a_word_is_a_step_of_undo),
        TEST_CASE(without_room_it_is_as_it_was),
        TEST_CASE(a_step_with_an_edit_in_each_page),
    };
    return test_run(cases, sizeof(cases) / sizeof(cases[0]));
}

#include "features/smaller_edits.h"

#include "blinky.h"

#include "base/arena.h"
#include "base/result.h"
#include "base/units.h"
#include "test.h"
#include "text/app.h"
#include "text/document.h"
#include "text/edit.h"
#include "text/reader.h"
#include "text/room.h"

#include <stdalign.h>
#include <stdbool.h>
#include <stddef.h>
#include <stdint.h>
#include <string.h>

#define MEMORY_BYTES (1U << 20U)
#define AFTER_BYTES_MAX 64U

static alignas(BK_ARENA_ALIGNMENT_BYTES_MAX) uint8_t memory[MEMORY_BYTES];

static bk_smaller smaller_open(uint32_t letters_max, uint32_t edits_max, uint32_t text_bytes_max) {
    const bk_smaller_limits limits = {.letters = {.letters_max = letters_max, .rounds_max = 64},
        .edits_max = edits_max,
        .text_bytes_max = text_bytes_max};
    bk_arena arena = bk_arena_open(memory, sizeof(memory));
    return bk_smaller_create(&arena, &limits);
}

static blk_edit edit_of(uint64_t start, uint64_t end, const char *text) {
    return (blk_edit){.start = start,
        .end = end,
        .text = (const uint8_t *)text,
        .text_bytes = strlen(text),
        .flags = BLK_EDIT_MOVES_ANCHORS};
}

static void edit_is(
    const bk_smaller *smaller, uint32_t index, uint64_t start, uint64_t end, const char *text) {
    TEST_CHECK(index < smaller->count);
    const blk_edit *edit = &smaller->edits[index];
    TEST_CHECK(edit->start == start);
    TEST_CHECK(edit->end == end);
    TEST_CHECK(edit->text_bytes == strlen(text));
    TEST_CHECK(edit->text_bytes == 0 || memcmp(edit->text, text, strlen(text)) == 0);
    TEST_CHECK(edit->flags == BLK_EDIT_MOVES_ANCHORS);
}

static bk_result smaller_run(
    bk_smaller *smaller, const char *text, const blk_edit *edits, uint32_t count) {
    app_memory app = {.allocations = 0};
    bk_document *document = app_document(&app, text, 65536);
    const bk_result result = bk_smaller_run(smaller, document, edits, count, false, UINT64_MAX);
    TEST_CHECK(bk_document_destroy(document) == BK_OK);
    TEST_CHECK(app.alive == 0);
    return result;
}

// "MoreMinimal", and "MoreMinimal, merge adjacent edits".
static void only_what_changes(void) {
    bk_smaller smaller = smaller_open(256, 16, 256);
    const blk_edit whole = edit_of(0, 16, "This is line One");
    TEST_CHECK(smaller_run(&smaller, "This is line one", &whole, 1) == BK_OK);
    TEST_CHECK(smaller.count == 1);
    edit_is(&smaller, 0, 13, 14, "O");
    // The first three touch, so they are one, and it changes nothing. They come in any order.
    const blk_edit edits[] = {edit_of(21, 23, "5"), edit_of(4, 8, ""),
        edit_of(0, 4, "one\ntwo\nthree\n"), edit_of(15, 16, "4"), edit_of(8, 14, "")};
    TEST_CHECK(smaller_run(&smaller, "one\ntwo\nthree\nfour\nfive", edits, 5) == BK_OK);
    TEST_CHECK(smaller.count == 2);
    edit_is(&smaller, 0, 15, 16, "4");
    edit_is(&smaller, 1, 21, 23, "5");
    TEST_CHECK(!smaller.is_coarse);
}

// "MoreMinimal, issue #15385 newline changes only", and the two after it.
static void breaks_are_breaks(void) {
    bk_smaller smaller = smaller_open(256, 16, 256);
    const blk_edit same = edit_of(0, 10, "{\r\n\t\"a\":1\r\n}");
    TEST_CHECK(smaller_run(&smaller, "{\n\t\"a\":1\n}", &same, 1) == BK_OK);
    TEST_CHECK(smaller.count == 0);
    const blk_edit other = edit_of(0, 10, "{\r\n\t\"b\":1\r\n}");
    TEST_CHECK(smaller_run(&smaller, "{\n\t\"a\":1\n}", &other, 1) == BK_OK);
    TEST_CHECK(smaller.count == 1);
    edit_is(&smaller, 0, 4, 5, "b");
    const blk_edit last = edit_of(27, 27, "\n");
    TEST_CHECK(smaller_run(&smaller, "package main\nfunc foo() {\n}", &last, 1) == BK_OK);
    TEST_CHECK(smaller.count == 1);
    edit_is(&smaller, 0, 27, 27, "\n");
    // Half a break in one text and half in the next one.
    const blk_edit halves[] = {edit_of(0, 1, "a\r"), edit_of(1, 3, "\nb")};
    TEST_CHECK(smaller_run(&smaller, "a\nb", halves, 2) == BK_OK);
    TEST_CHECK(smaller.count == 0);
    // A server leaves half a break before the end of a line.
    const blk_edit half = edit_of(0, 1, "b\r");
    TEST_CHECK(smaller_run(&smaller, "a\r\nc\r\n", &half, 1) == BK_OK);
    TEST_CHECK(smaller.count == 1);
    edit_is(&smaller, 0, 0, 1, "b");
}

static void whole_letters(void) {
    bk_smaller smaller = smaller_open(1024, 16, 256);
    const blk_edit edit = edit_of(0, 6,
        "a\xF0\x9F\x98\x83"
        "b");
    TEST_CHECK(smaller_run(&smaller,
                   "a\xF0\x9F\x98\x80"
                   "b",
                   &edit, 1) == BK_OK);
    TEST_CHECK(smaller.count == 1);
    edit_is(&smaller, 0, 1, 5, "\xF0\x9F\x98\x83");
    // Letters of three bytes, that are cut where the text is read by pieces.
    char before[700] = "a";
    char after[700] = "a";
    for (uint32_t index = 0; index < 200; index += 1) {
        test_text_add(before, sizeof(before), "\xE6\xBC\xA2");
        test_text_add(after, sizeof(after), index == 150 ? "\xC3\xA9" : "\xE6\xBC\xA2");
    }
    const blk_edit large = edit_of(0, 601, after);
    TEST_CHECK(smaller_run(&smaller, before, &large, 1) == BK_OK);
    TEST_CHECK(smaller.count == 1);
    edit_is(&smaller, 0, 451, 454, "\xC3\xA9");
}

// What does not fit stays as it is, and is still right.
static void without_room(void) {
    bk_smaller smaller = smaller_open(8, 2, 4);
    const blk_edit large = edit_of(0, 9, "abcdXfghi");
    TEST_CHECK(smaller_run(&smaller, "abcdefghi", &large, 1) == BK_OK);
    TEST_CHECK(smaller.count == 1);
    TEST_CHECK(smaller.is_coarse);
    edit_is(&smaller, 0, 0, 9, "abcdXfghi");
    const blk_edit same = edit_of(0, 9, "abcdefghi");
    TEST_CHECK(smaller_run(&smaller, "abcdefghi", &same, 1) == BK_OK);
    TEST_CHECK(smaller.count == 0);
    TEST_CHECK(!smaller.is_coarse);
    // Two changes in the first one, and only one is left for it.
    const blk_edit two[] = {edit_of(0, 5, "XbcdX"), edit_of(6, 7, "")};
    TEST_CHECK(smaller_run(&smaller, "abcdefghi", two, 2) == BK_OK);
    TEST_CHECK(smaller.count == 2);
    TEST_CHECK(smaller.is_coarse);
    edit_is(&smaller, 0, 0, 5, "XbcdX");
    edit_is(&smaller, 1, 6, 7, "");
    // More text than what is kept.
    const blk_edit long_text = edit_of(1, 1, "12345");
    TEST_CHECK(smaller_run(&smaller, "ab", &long_text, 1) == BK_OK);
    TEST_CHECK(smaller.is_coarse);
    edit_is(&smaller, 0, 1, 1, "12345");
    TEST_CHECK(smaller_run(&smaller, "ab", two, 3) == BK_LIMIT_REACHED);
}

// Writes in `after` the text that some edits leave, with whatever limits.
static void text_after(
    bk_smaller *smaller, const char *text, const blk_edit *edits, uint64_t steps_max, char *after) {
    app_memory app = {.allocations = 0};
    bk_answer answer;
    bk_document *document = app_document(&app, text, 256);
    TEST_CHECK(bk_smaller_run(smaller, document, edits, 3, false, steps_max) == BK_OK);
    const bk_edit_batch batch = {.edits = smaller->edits, .count = smaller->count};
    TEST_CHECK(bk_document_edit(document, &batch, &answer) == BK_OK);
    const bk_reader reader = bk_document_reader(document);
    const uint32_t size = (uint32_t)bk_reader_copy(
        &reader, (bk_byte){0}, (uint8_t *)after, AFTER_BYTES_MAX - 1U);
    after[size] = 0;
    TEST_CHECK(bk_document_destroy(document) == BK_OK);
}

// A break may be cut anywhere between edits that touch, and what stays for want of room leaves the
// same text as what gets smaller.
static void cut_breaks_without_room(void) {
    static const char *const texts[] = {"", "A", "A\r", "\r", "\nB", "\n", "\r\n", "\rB"};
    static const char *const documents[] = {"a\nb\ncd", "a\r\nb\r\ncd"};
    static const uint32_t limits[][4] = {
        {256, 16, 256, 1}, {1, 16, 256, 0}, {256, 16, 1, 0}, {256, 3, 256, 0}};
    static char expected[AFTER_BYTES_MAX];
    static char after[AFTER_BYTES_MAX];
    for (uint32_t index = 0; index < 8U * 8U * 8U * 2U * 4U; index += 1) {
        const blk_edit edits[] = {edit_of(0, 1, texts[index % 8U]),
            edit_of(1, 2, texts[index / 8U % 8U]), edit_of(2, 3, texts[index / 64U % 8U])};
        const char *text = documents[index / 512U % 2U];
        const uint32_t *limit = limits[index / 1024U];
        bk_smaller smaller = smaller_open(256, 16, 256);
        text_after(&smaller, text, edits, UINT64_MAX, expected);
        TEST_CHECK(!smaller.is_coarse);
        smaller = smaller_open(limit[0], limit[1], limit[2]);
        text_after(&smaller, text, edits, limit[3] == 0 ? UINT64_MAX : limit[3], after);
        TEST_CHECK(strcmp(after, expected) == 0);
    }
    // The first break needs an edit of its own, and there is no room for it.
    const blk_edit edits[] = {edit_of(0, 1, "A\r"), edit_of(1, 2, "B")};
    bk_smaller smaller = smaller_open(1, 3, 256);
    TEST_CHECK(smaller_run(&smaller, "a\r\nb", edits, 2) == BK_OK);
    TEST_CHECK(smaller.count == 3);
    smaller = smaller_open(1, 2, 256);
    TEST_CHECK(smaller_run(&smaller, "a\r\nb", edits, 2) == BK_LIMIT_REACHED);
}

static void bad_edits(void) {
    bk_smaller smaller = smaller_open(64, 8, 64);
    const blk_edit over[] = {edit_of(0, 3, "x"), edit_of(2, 4, "y")};
    TEST_CHECK(smaller_run(&smaller, "abcdef", over, 2) == BK_INVALID);
    const blk_edit outside = edit_of(3, 9, "x");
    TEST_CHECK(smaller_run(&smaller, "abcdef", &outside, 1) == BK_INVALID);
    const blk_edit inside = edit_of(1, 2, "x");
    TEST_CHECK(smaller_run(&smaller, "\xC3\xA9\xC3\xA9", &inside, 1) == BK_INVALID);
    const blk_edit cut = edit_of(0, 1, "\xC3");
    TEST_CHECK(smaller_run(&smaller, "abc", &cut, 1) == BK_INVALID);
    TEST_CHECK(smaller_run(&smaller, "abc", NULL, 0) == BK_OK);
    TEST_CHECK(smaller.count == 0);
}

int main(void) {
    static const test_case cases[] = {
        TEST_CASE(only_what_changes),
        TEST_CASE(breaks_are_breaks),
        TEST_CASE(whole_letters),
        TEST_CASE(without_room),
        TEST_CASE(cut_breaks_without_room),
        TEST_CASE(bad_edits),
    };
    return test_run(cases, sizeof(cases) / sizeof(cases[0]));
}

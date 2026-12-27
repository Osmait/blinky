// Only with `blinky.h`, as an app.
#include "blinky.h"

#include "test.h"
#include "text/app.h"

#include <stdbool.h>
#include <stddef.h>
#include <stdint.h>
#include <string.h>

// A letter of two bytes, one of four, and an `e` with its accent apart.
static const char sample[] = "a\xC3\xB1\xF0\x9F\x98\x80\nFoo foo e\xCC\x81!\n";

static blk_document *sample_open(app_memory *memory) {
    const blk_document_options options = {
        .size = sizeof(options),
        .allocator = app_allocator(memory),
        .text = (const uint8_t *)sample,
        .text_bytes = sizeof(sample) - 1U,
        .text_bytes_max = 4096,
    };
    blk_document *document = NULL;
    TEST_CHECK(blk_document_create(&options, &document) == BLK_OK);
    return document;
}

static void every_way_to_say_a_place(void) {
    app_memory memory = {.allocations = 0};
    blk_document *document = sample_open(&memory);
    const blk_text *text = blk_document_text(document);
    blk_place place;
    TEST_CHECK(blk_text_place(text, 7, &place) == BLK_OK);
    TEST_CHECK(place.point == 3);
    TEST_CHECK(place.unit == 4);
    TEST_CHECK(blk_text_place(text, 5, &place) == BLK_INVALID);
    TEST_CHECK(blk_text_end(text).line == 2);

    uint64_t start = 0;
    uint64_t end = 0;
    TEST_CHECK(blk_text_line(text, 1, &start, &end) == BLK_OK);
    TEST_CHECK(start == 8);
    TEST_CHECK(end == 20);
    TEST_CHECK(blk_text_line(text, 3, &start, &end) == BLK_INVALID);

    const blk_position inside = {.line = 0, .column = 3};
    TEST_CHECK(blk_text_position_find(text, inside, BLK_ENCODING_UTF16, &start) == BLK_OK);
    TEST_CHECK(start == 3);
    const blk_position far = {.line = UINT64_MAX, .column = UINT64_MAX};
    TEST_CHECK(blk_text_position_find(text, far, BLK_ENCODING_UTF8, &start) == BLK_OK);
    TEST_CHECK(start == sizeof(sample) - 1U);
    blk_position position;
    TEST_CHECK(blk_text_position_of(text, 7, BLK_ENCODING_UTF16, &position) == BLK_OK);
    TEST_CHECK(position.column == 4);
    TEST_CHECK(blk_text_position_of(text, 7, BLK_ENCODING_UTF32, &position) == BLK_OK);
    TEST_CHECK(position.column == 3);
    TEST_CHECK(blk_text_position_of(text, 7, 3, &position) == BLK_UNSUPPORTED);
    const blk_position first = {.line = 0, .column = 0};
    TEST_CHECK(
        blk_text_range_find(text, inside, first, BLK_ENCODING_UTF16, &start, &end) == BLK_OK);
    TEST_CHECK(start == 0);
    TEST_CHECK(end == 7);
    TEST_CHECK(blk_document_destroy(document) == BLK_OK);
}

static void the_cursor_goes_over_whole_letters(void) {
    app_memory memory = {.allocations = 0};
    blk_document *document = sample_open(&memory);
    const blk_text *text = blk_document_text(document);
    uint64_t byte = 0;
    TEST_CHECK(blk_text_grapheme_after(text, 16, &byte) == BLK_OK);
    TEST_CHECK(byte == 19);
    TEST_CHECK(blk_text_grapheme_after(text, 17, &byte) == BLK_OK);
    TEST_CHECK(byte == 19);
    TEST_CHECK(blk_text_grapheme_before(text, 19, &byte) == BLK_OK);
    TEST_CHECK(byte == 16);
    TEST_CHECK(blk_text_grapheme_before(text, 17, &byte) == BLK_OK);
    TEST_CHECK(byte == 16);
    TEST_CHECK(blk_text_grapheme_before(text, 0, &byte) == BLK_OK);
    TEST_CHECK(byte == 0);
    TEST_CHECK(blk_text_grapheme_after(text, 2, &byte) == BLK_INVALID);
    TEST_CHECK(blk_document_destroy(document) == BLK_OK);
}

// Each of them is one letter for a person, of more bytes than what is looked at (#587).
static void the_cursor_always_gets_to_the_end(void) {
    static const char *const parts[] = {
        "\xCC\x81", "\xF0\x9F\x91\xA8\xE2\x80\x8D", "\xE0\xA4\x95\xE0\xA5\x8D"};
    static char written[200001];
    for (uint32_t index = 0; index < sizeof(parts) / sizeof(parts[0]); index += 1) {
        const size_t part = strlen(parts[index]);
        const size_t size = 200000U / part * part;
        for (size_t at = 0; at < size; at += 1) written[at] = parts[index][at % part];
        app_memory memory = {.allocations = 0};
        const blk_document_options options = {.size = sizeof(options),
            .allocator = app_allocator(&memory),
            .text = (const uint8_t *)written,
            .text_bytes = size,
            .text_bytes_max = 1U << 20U};
        blk_document *document = NULL;
        TEST_CHECK(blk_document_create(&options, &document) == BLK_OK);
        const blk_text *text = blk_document_text(document);
        uint64_t place = 0;
        for (uint32_t step = 0; place < size; step += 1) {
            uint64_t after = 0;
            TEST_CHECK(step < 8);
            TEST_CHECK(blk_text_grapheme_after(text, place, &after) == BLK_OK);
            TEST_CHECK(after > place);
            place = after;
        }
        TEST_CHECK(blk_text_grapheme_after(text, size, &place) == BLK_OK);
        TEST_CHECK(place == size);
        // From the middle of it, as a cursor that comes from outside.
        TEST_CHECK(blk_text_grapheme_after(text, 100000U / part * part, &place) == BLK_OK);
        TEST_CHECK(place > 100000U / part * part);
        for (uint32_t step = 0; place > 0; step += 1) {
            uint64_t before = 0;
            TEST_CHECK(step < 8);
            TEST_CHECK(blk_text_grapheme_before(text, place, &before) == BLK_OK);
            TEST_CHECK(before < place);
            place = before;
        }
        TEST_CHECK(blk_document_destroy(document) == BLK_OK);
    }
}

static void a_file_is_written_in_parts(void) {
    app_memory memory = {.allocations = 0};
    blk_document *document = sample_open(&memory);
    const blk_text *text = blk_document_text(document);
    static const char expected[] = "\xEF\xBB\xBF"
                                   "a\xC3\xB1\xF0\x9F\x98\x80\r\nFoo foo e\xCC\x81!\r\n";
    blk_save save = {.size = sizeof(save), .newline = BLK_NEWLINE_CRLF, .flags = BLK_SAVE_MARK};
    uint8_t file[64];
    uint64_t size = 0;
    uint64_t written = 1;
    while (written > 0) {
        TEST_CHECK(blk_text_save(text, &save, &file[size], 4, &written) == BLK_OK);
        size += written;
    }
    TEST_CHECK(size == sizeof(expected) - 1U);
    TEST_CHECK(memcmp(file, expected, (size_t)size) == 0);

    blk_save wrong = {.size = sizeof(wrong), .flags = BLK_SAVE_MARK};
    TEST_CHECK(blk_text_save(text, &wrong, file, 3, &written) == BLK_INVALID);
    // Without room it also says zero, and it is not the end.
    wrong.flags = 0;
    TEST_CHECK(blk_text_save(text, &wrong, NULL, 0, &written) == BLK_OK && written == 0);
    TEST_CHECK(blk_text_save(text, &wrong, file, 1, &written) == BLK_OK && written == 1);
    wrong = (blk_save){.size = sizeof(wrong), .newline = BLK_NEWLINE_CRLF, .stage = 2};
    TEST_CHECK(blk_text_save(text, &wrong, file, 9, &written) == BLK_INVALID);
    wrong = (blk_save){.size = sizeof(wrong), .byte = 99};
    TEST_CHECK(blk_text_save(text, &wrong, file, 9, &written) == BLK_INVALID);
    TEST_CHECK(blk_document_destroy(document) == BLK_OK);
}

static uint32_t matches_count(const blk_text *text, const char *pattern, uint32_t flags) {
    const blk_search_options options = {.size = sizeof(options),
        .flags = flags,
        .pattern = (const uint8_t *)pattern,
        .pattern_bytes = strlen(pattern),
        .end = blk_text_end(text).byte};
    blk_search search;
    TEST_CHECK(blk_search_open(text, &options, &search) == BLK_OK);
    uint32_t count = 0;
    for (uint32_t call = 0; call < 1000; call += 1) {
        blk_match match;
        const uint32_t state = blk_search_next(&search, 1, &match);
        if (state == BLK_SEARCH_END) return count;
        if (state == BLK_SEARCH_MORE) continue;
        TEST_CHECK(match.end - match.start == strlen(pattern));
        count += 1;
    }
    TEST_CHECK(false);
    return 0;
}

static void a_search_finds(void) {
    app_memory memory = {.allocations = 0};
    blk_document *document = sample_open(&memory);
    const blk_text *text = blk_document_text(document);
    TEST_CHECK(matches_count(text, "foo", 0) == 1);
    TEST_CHECK(matches_count(text, "foo", BLK_SEARCH_IGNORES_CASE) == 2);
    blk_search search;
    blk_search_options options = {.size = sizeof(options), .pattern = (const uint8_t *)"a"};
    TEST_CHECK(blk_search_open(text, &options, &search) == BLK_INVALID);
    options.pattern_bytes = 1;
    options.end = 1000;
    TEST_CHECK(blk_search_open(text, &options, &search) == BLK_INVALID);
    options.end = 3;
    options.flags = 4;
    TEST_CHECK(blk_search_open(text, &options, &search) == BLK_UNSUPPORTED);
    TEST_CHECK(blk_document_destroy(document) == BLK_OK);
}

static void chunks_make_the_text(void) {
    app_memory memory = {.allocations = 0};
    blk_document *document = sample_open(&memory);
    const blk_text *text = blk_document_text(document);
    uint64_t byte = 0;
    uint64_t size = 1;
    while (size > 0) {
        const uint8_t *letters = NULL;
        TEST_CHECK(blk_text_chunk(text, byte, &letters, &size) == BLK_OK);
        if (size > 0) TEST_CHECK(memcmp(letters, &sample[byte], (size_t)size) == 0);
        byte += size;
    }
    TEST_CHECK(byte == sizeof(sample) - 1U);
    const uint8_t *letters = NULL;
    TEST_CHECK(blk_text_chunk(text, byte + 1U, &letters, &size) == BLK_INVALID);
    TEST_CHECK(blk_document_destroy(document) == BLK_OK);
}

static void the_indentation_is_guessed(void) {
    app_memory memory = {.allocations = 0};
    static const uint8_t text[] = "a\n  b\n    c\n  d\n";
    const blk_document_options options = {.size = sizeof(options),
        .allocator = app_allocator(&memory),
        .text = text,
        .text_bytes = sizeof(text) - 1U,
        .text_bytes_max = 4096};
    blk_document *document = NULL;
    TEST_CHECK(blk_document_create(&options, &document) == BLK_OK);
    uint32_t tab_size = 4;
    uint32_t inserts_spaces = 0;
    blk_text_guess_indentation(blk_document_text(document), &tab_size, &inserts_spaces);
    TEST_CHECK(tab_size == 2);
    TEST_CHECK(inserts_spaces == 1);
    TEST_CHECK(blk_document_destroy(document) == BLK_OK);
    // Nothing is indented here, so the usual ones stay.
    document = sample_open(&memory);
    tab_size = 3;
    inserts_spaces = 1;
    blk_text_guess_indentation(blk_document_text(document), &tab_size, &inserts_spaces);
    TEST_CHECK(tab_size == 3);
    TEST_CHECK(inserts_spaces == 1);
    TEST_CHECK(blk_document_destroy(document) == BLK_OK);
}

int main(void) {
    static const test_case cases[] = {
        TEST_CASE(every_way_to_say_a_place),
        TEST_CASE(the_cursor_goes_over_whole_letters),
        TEST_CASE(the_cursor_always_gets_to_the_end),
        TEST_CASE(a_file_is_written_in_parts),
        TEST_CASE(a_search_finds),
        TEST_CASE(chunks_make_the_text),
        TEST_CASE(the_indentation_is_guessed),
    };
    return test_run(cases, sizeof(cases) / sizeof(cases[0]));
}

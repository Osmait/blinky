#include "text/letters.h"

#include "base/result.h"
#include "base/units.h"
#include "test.h"
#include "text/app.h"
#include "text/document.h"
#include "text/reader.h"
#include "text/spelled.h"

#include <stddef.h>
#include <stdint.h>

// A text in pieces, with letters of every size. Both ways give the same letters.
static void it_goes_over_the_pieces_in_both_ways(void) {
    static const uint32_t expected[] = {'a', 0xF1, '\n', 0x4F60, 0x1F600, 'z', 0x10FFFF};
    const uint32_t count = sizeof(expected) / sizeof(expected[0]);
    app_memory memory = {.allocations = 0};
    bk_document *document = app_document(&memory, "a\xE4\xBD\xA0z", 4096);
    app_edit(document, 1, 1, "\xC3\xB1\n");
    app_edit(document, 7, 7, "\xF0\x9F\x98\x80");
    app_edit(document, 12, 12, "\xF4\x8F\xBF\xBF");
    const bk_reader reader = bk_document_reader(document);
    bk_letters letters = bk_letters_open(&reader, (bk_byte){0});
    uint32_t point = 0;
    TEST_CHECK(!bk_letters_back(&letters, &point));
    for (uint32_t index = 0; index < count; index += 1) {
        TEST_CHECK(bk_letters_next(&letters, &point));
        TEST_CHECK(point == expected[index]);
        // One back and one more time.
        TEST_CHECK(bk_letters_back(&letters, &point));
        TEST_CHECK(point == expected[index]);
        TEST_CHECK(bk_letters_next(&letters, &point));
    }
    TEST_CHECK(letters.place.at == 16);
    TEST_CHECK(!bk_letters_next(&letters, &point));
    for (uint32_t index = count; index > 0; index -= 1) {
        TEST_CHECK(bk_letters_back(&letters, &point));
        TEST_CHECK(point == expected[index - 1U]);
    }
    TEST_CHECK(letters.place.at == 0);
    TEST_CHECK(bk_document_destroy(document) == BK_OK);
}

// The same letters from who has them, and not from a document.
static void it_reads_the_text_of_somebody_else(void) {
    static const uint32_t expected[] = {'a', 0x4F60, 0x1F600, 'z'};
    const bk_letters_source *source = spelled_source("a\xE4\xBD\xA0\xF0\x9F\x98\x80z");
    bk_letters letters = bk_letters_open_text(source, 7, (bk_byte){0});
    uint32_t point = 0;
    TEST_CHECK(!bk_letters_back(&letters, &point));
    for (uint32_t index = 0; index < 4; index += 1) {
        TEST_CHECK(bk_letters_next(&letters, &point) && point == expected[index]);
    }
    TEST_CHECK(!bk_letters_next(&letters, &point) && letters.place.at == 9);
    for (uint32_t index = 4; index > 0; index -= 1) {
        TEST_CHECK(bk_letters_back(&letters, &point) && point == expected[index - 1U]);
    }
    // Inside of a letter, it starts at that letter.
    letters = bk_letters_open_text(source, 7, (bk_byte){6});
    TEST_CHECK(letters.place.at == 4);
    TEST_CHECK(bk_letters_next(&letters, &point) && point == 0x1F600);
    letters = bk_letters_open_text(source, 7, (bk_byte){9});
    TEST_CHECK(letters.place.at == 9);
}

static void open_inside_a_letter(void) {
    app_memory memory = {.allocations = 0};
    const bk_document *document = app_document(&memory, "\xC3\xB1", 4096);
    const bk_reader reader = bk_document_reader(document);
    (void)bk_letters_open(&reader, (bk_byte){1});
}

static void misuse_stops_the_program(void) {
    TEST_CHECK_ASSERTS(open_inside_a_letter, "bk_reader_is_place");
}

int main(void) {
    static const test_case cases[] = {
        TEST_CASE(it_goes_over_the_pieces_in_both_ways),
        TEST_CASE(it_reads_the_text_of_somebody_else),
        TEST_CASE(misuse_stops_the_program),
    };
    return test_run(cases, sizeof(cases) / sizeof(cases[0]));
}

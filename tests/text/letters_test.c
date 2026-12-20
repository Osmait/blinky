#include "text/letters.h"

#include "base/result.h"
#include "base/units.h"
#include "test.h"
#include "text/app.h"
#include "text/document.h"
#include "text/reader.h"

#include <stddef.h>
#include <stdint.h>

// A text in pieces, with letters of every size. Both ways give the same letters.
static void it_goes_over_the_pieces_in_both_ways(void) {
    static const uint32_t expected[] = {'a', 0xF1, '\n', 0x4F60, 0x1F600, 'z', 0x10FFFF};
    const uint32_t count = sizeof(expected) / sizeof(expected[0]);
    app_memory memory = {.allocations = 0};
    blk_document *document = app_document(&memory, "a\xE4\xBD\xA0z", 4096);
    app_edit(document, 1, 1, "\xC3\xB1\n");
    app_edit(document, 7, 7, "\xF0\x9F\x98\x80");
    app_edit(document, 12, 12, "\xF4\x8F\xBF\xBF");
    const blk_reader reader = blk_document_reader(document);
    blk_letters letters = blk_letters_open(&reader, (blk_byte){0});
    uint32_t point = 0;
    TEST_CHECK(!blk_letters_back(&letters, &point));
    for (uint32_t index = 0; index < count; index += 1) {
        TEST_CHECK(blk_letters_next(&letters, &point));
        TEST_CHECK(point == expected[index]);
        // One back and one more time.
        TEST_CHECK(blk_letters_back(&letters, &point));
        TEST_CHECK(point == expected[index]);
        TEST_CHECK(blk_letters_next(&letters, &point));
    }
    TEST_CHECK(letters.place.at == 16);
    TEST_CHECK(!blk_letters_next(&letters, &point));
    for (uint32_t index = count; index > 0; index -= 1) {
        TEST_CHECK(blk_letters_back(&letters, &point));
        TEST_CHECK(point == expected[index - 1U]);
    }
    TEST_CHECK(letters.place.at == 0);
    TEST_CHECK(blk_document_destroy(document) == BLK_OK);
}

static void open_inside_a_letter(void) {
    app_memory memory = {.allocations = 0};
    const blk_document *document = app_document(&memory, "\xC3\xB1", 4096);
    const blk_reader reader = blk_document_reader(document);
    (void)blk_letters_open(&reader, (blk_byte){1});
}

static void misuse_stops_the_program(void) {
    TEST_CHECK_ASSERTS(open_inside_a_letter, "blk_reader_is_place");
}

int main(void) {
    static const test_case cases[] = {
        TEST_CASE(it_goes_over_the_pieces_in_both_ways),
        TEST_CASE(misuse_stops_the_program),
    };
    return test_run(cases, sizeof(cases) / sizeof(cases[0]));
}

// The spot of each byte of a text, and back, against counting the letters one by one.
#include "edit/spots.h"

#include "base/result.h"
#include "base/units.h"
#include "base/utf8.h"
#include "edit/cursor.h"
#include "test.h"
#include "text/app.h"
#include "text/blocks.h"
#include "text/document.h"
#include "text/reader.h"

#include <stdint.h>
#include <string.h>

static const char text[] = "\nab\n\xC3\xA9\xE4\xB8\xAD\xF0\x9F\x98\x80z\n\nlast";

static void a_byte_is_the_same_after_going_to_its_spot(void) {
    app_memory memory = {.allocations = 0};
    bk_document *document = app_document(&memory, text, 4096);
    const bk_reader reader = bk_document_reader(document);
    bk_spot wanted = {.column = 0};
    uint32_t units = 0;
    const uint32_t end = (uint32_t)strlen(text);
    for (uint32_t byte = 0; byte <= end;) {
        const bk_spot spot = bk_spot_at(&reader, byte);
        TEST_CHECK(bk_spot_is_same(spot, wanted));
        TEST_CHECK(bk_spot_byte(&reader, spot) == byte);
        const bk_spot in_units = bk_spot_in_units(&reader, spot);
        TEST_CHECK(in_units.line.at == wanted.line.at);
        TEST_CHECK(in_units.column == units);
        if (byte == end) break;
        const uint32_t size = bk_utf8_letter_bytes((const uint8_t *)&text[byte], end - byte);
        TEST_CHECK(size > 0);
        wanted.column += size;
        units += size == BK_UTF8_LETTER_BYTES_MAX ? 2U : 1U;
        if (text[byte] == '\n') {
            wanted = (bk_spot){.line = {wanted.line.at + 1U}, .column = 0};
            units = 0;
        }
        byte += size;
    }
    TEST_CHECK(bk_document_destroy(document) == BK_OK);
}

// Forward by a little, by a lot, and now and then back, over pieces of any size.
static void the_next_spot_is_the_one_of_its_byte(void) {
    app_memory memory = {.allocations = 0};
    bk_document *document = app_document(&memory, "", 1U << 20U);
    test_random random = {.state = 3};
    static const char *const texts[] = {"\n", "abc", "\xC3\xB1", "a\nb\n", "one two\nthree four"};
    for (uint32_t turn = 0; turn < 900; turn += 1) {
        const bk_reader reader = bk_document_reader(document);
        uint32_t place = test_random_next(&random) % (bk_reader_end(&reader).of[BK_SUM_BYTES] + 1U);
        while (!bk_reader_is_place(&reader, place)) place -= 1;
        app_edit(document, place, place, texts[turn % 5U]);
    }
    const bk_reader reader = bk_document_reader(document);
    const uint32_t end = bk_reader_end(&reader).of[BK_SUM_BYTES];
    bk_spots_walk walk = {.byte = 0};
    uint32_t byte = 0;
    for (uint32_t step = 0; step < 20000; step += 1) {
        const uint32_t kind = test_random_next(&random) % 32U;
        const uint32_t more = test_random_next(&random) % (kind == 0 ? 3000U : 20U);
        byte = kind == 1 ? test_random_next(&random) % (end + 1U) : byte + more;
        if (byte > end) byte = 0;
        while (!bk_reader_is_place(&reader, byte)) byte -= 1;
        const bk_spot spot = bk_spot_next(&reader, byte, &walk);
        TEST_CHECK(bk_spot_is_same(spot, bk_spot_at(&reader, byte)));
        TEST_CHECK(walk.byte == byte);
    }
    TEST_CHECK(bk_document_destroy(document) == BK_OK);
}

static void spot_inside_of_a_letter(void) {
    app_memory memory = {.allocations = 0};
    const bk_reader reader = bk_document_reader(app_document(&memory, text, 4096));
    (void)bk_spot_at(&reader, 5);
}

static void misuse_stops_the_program(void) {
    TEST_CHECK_ASSERTS(spot_inside_of_a_letter, "bk_reader_is_place");
}

int main(void) {
    static const test_case cases[] = {
        TEST_CASE(a_byte_is_the_same_after_going_to_its_spot),
        TEST_CASE(the_next_spot_is_the_one_of_its_byte),
        TEST_CASE(misuse_stops_the_program),
    };
    return test_run(cases, sizeof(cases) / sizeof(cases[0]));
}

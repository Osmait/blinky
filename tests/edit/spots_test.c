// The spot of each byte of a text, and back, against counting the letters one by one.
#include "edit/spots.h"

#include "base/result.h"
#include "base/units.h"
#include "base/utf8.h"
#include "edit/cursor.h"
#include "test.h"
#include "text/app.h"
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
        TEST_CASE(misuse_stops_the_program),
    };
    return test_run(cases, sizeof(cases) / sizeof(cases[0]));
}

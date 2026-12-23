#include "text/reader.h"

#include "base/result.h"
#include "base/tree_nodes.h"
#include "base/units.h"
#include "test.h"
#include "text/app.h"
#include "text/blocks.h"
#include "text/document.h"

#include <stddef.h>
#include <stdint.h>
#include <string.h>

// `text/document_model.c` compares every place with a slow version. These are the edges.
static void an_empty_text_has_one_place(void) {
    app_memory memory = {.allocations = 0};
    bk_document *document = app_document(&memory, "", 4096);
    const bk_reader reader = bk_document_reader(document);
    TEST_CHECK(bk_reader_is_place(&reader, 0));
    TEST_CHECK(!bk_reader_is_place(&reader, 1));
    TEST_CHECK(bk_reader_chunk_after(&reader, (bk_byte){0}).size_bytes == 0);
    TEST_CHECK(bk_reader_chunk_before(&reader, (bk_byte){0}).size_bytes == 0);
    TEST_CHECK(bk_reader_place(&reader, (bk_byte){0}).of[BK_SUM_UNITS] == 0);
    TEST_CHECK(bk_reader_locate(&reader, BK_SUM_BREAKS, 0).of[BK_SUM_BYTES] == 0);
    TEST_CHECK(bk_document_destroy(document) == BK_OK);
}

static void a_copy_goes_over_the_pieces(void) {
    app_memory memory = {.allocations = 0};
    bk_document *document = app_document(&memory, "one three", 4096);
    app_edit(document, 4, 4, "two ");
    app_edit(document, 13, 13, "\n\xF0\x9F\x98\x80");
    const bk_reader reader = bk_document_reader(document);
    app_text_check(&reader, "one two three\n\xF0\x9F\x98\x80");
    uint8_t part[6] = {0};
    TEST_CHECK(bk_reader_copy(&reader, (bk_byte){2}, part, 5) == 5);
    TEST_CHECK(memcmp(part, "e two", 6) == 0);
    TEST_CHECK(bk_reader_copy(&reader, (bk_byte){18}, part, 5) == 0);
    const bk_tree_sums line = bk_reader_locate(&reader, BK_SUM_BREAKS, 1);
    TEST_CHECK(line.of[BK_SUM_BYTES] == 14);
    // In the middle of a pair of UTF-16: before it.
    TEST_CHECK(bk_reader_locate(&reader, BK_SUM_UNITS, 15).of[BK_SUM_BYTES] == 14);
    TEST_CHECK(bk_document_destroy(document) == BK_OK);
}

static void place_after_the_end(void) {
    app_memory memory = {.allocations = 0};
    const bk_document *document = app_document(&memory, "abc", 4096);
    const bk_reader reader = bk_document_reader(document);
    (void)bk_reader_place(&reader, (bk_byte){4});
}

static void place_inside_a_letter(void) {
    app_memory memory = {.allocations = 0};
    const bk_document *document = app_document(&memory, "\xC3\xB1", 4096);
    const bk_reader reader = bk_document_reader(document);
    (void)bk_reader_place(&reader, (bk_byte){1});
}

static void misuse_stops_the_program(void) {
    TEST_CHECK_ASSERTS(place_after_the_end, "byte <=");
    TEST_CHECK_ASSERTS(place_inside_a_letter, "bk_utf8_is_tail");
}

// Short lines, empty ones and long ones, in blocks and pieces that end anywhere.
static void a_line_is_between_its_breaks(void) {
    static char text[60000];
    test_random random = {.state = 11};
    for (uint32_t at = 0; at < sizeof(text) - 1U; at += 1) {
        const uint32_t one_in = at / 6000U % 3U == 0 ? 3U : 700U;
        text[at] = test_random_next(&random) % one_in == 0 ? '\n' : 'x';
    }
    text[sizeof(text) - 1U] = 0;
    app_memory memory = {.allocations = 0};
    bk_document *document = app_document(&memory, text, 1U << 20U);
    for (uint32_t turn = 0; turn < 40; turn += 1) {
        const bk_reader reader = bk_document_reader(document);
        const uint32_t breaks = bk_reader_end(&reader).of[BK_SUM_BREAKS];
        const uint32_t bytes = bk_reader_end(&reader).of[BK_SUM_BYTES];
        bk_line_bytes before = {.start = 0};
        for (uint32_t line = 0; line <= breaks; line += 1) {
            const uint32_t start = bk_reader_locate(&reader, BK_SUM_BREAKS, line).of[BK_SUM_BYTES];
            const uint32_t end =
                line == breaks
                    ? bytes
                    : bk_reader_locate(&reader, BK_SUM_BREAKS, line + 1U).of[BK_SUM_BYTES] - 1U;
            const bk_line_bytes own = bk_reader_line(&reader, (bk_line){line});
            TEST_CHECK(own.start == start);
            TEST_CHECK(own.end == end);
            if (line > 0) {
                const bk_line_bytes next = bk_reader_line_next(&reader, (bk_line){line}, before);
                TEST_CHECK(next.start == start);
                TEST_CHECK(next.end == end);
            }
            before = own;
        }
        const uint32_t place = test_random_next(&random) % (bytes + 1U);
        app_edit(document, place, place, turn % 3U == 0 ? "a\nb" : turn % 3U == 1 ? "\n" : "ab");
    }
    TEST_CHECK(bk_document_destroy(document) == BK_OK);
}

int main(void) {
    static const test_case cases[] = {
        TEST_CASE(an_empty_text_has_one_place),
        TEST_CASE(a_copy_goes_over_the_pieces),
        TEST_CASE(a_line_is_between_its_breaks),
        TEST_CASE(misuse_stops_the_program),
    };
    return test_run(cases, sizeof(cases) / sizeof(cases[0]));
}

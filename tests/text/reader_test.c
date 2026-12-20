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

int main(void) {
    static const test_case cases[] = {
        TEST_CASE(an_empty_text_has_one_place),
        TEST_CASE(a_copy_goes_over_the_pieces),
        TEST_CASE(misuse_stops_the_program),
    };
    return test_run(cases, sizeof(cases) / sizeof(cases[0]));
}

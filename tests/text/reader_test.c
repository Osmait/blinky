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
    ed_document *document = app_document(&memory, "", 4096);
    const ed_reader reader = ed_document_reader(document);
    TEST_CHECK(ed_reader_is_place(&reader, 0));
    TEST_CHECK(!ed_reader_is_place(&reader, 1));
    TEST_CHECK(ed_reader_chunk_after(&reader, (ed_byte){0}).size_bytes == 0);
    TEST_CHECK(ed_reader_chunk_before(&reader, (ed_byte){0}).size_bytes == 0);
    TEST_CHECK(ed_reader_place(&reader, (ed_byte){0}).of[ED_SUM_UNITS] == 0);
    TEST_CHECK(ed_reader_locate(&reader, ED_SUM_BREAKS, 0).of[ED_SUM_BYTES] == 0);
    TEST_CHECK(ed_document_destroy(document) == ED_OK);
}

static void a_copy_goes_over_the_pieces(void) {
    app_memory memory = {.allocations = 0};
    ed_document *document = app_document(&memory, "one three", 4096);
    app_edit(document, 4, 4, "two ");
    app_edit(document, 13, 13, "\n\xF0\x9F\x98\x80");
    const ed_reader reader = ed_document_reader(document);
    app_text_check(&reader, "one two three\n\xF0\x9F\x98\x80");
    uint8_t part[6] = {0};
    TEST_CHECK(ed_reader_copy(&reader, (ed_byte){2}, part, 5) == 5);
    TEST_CHECK(memcmp(part, "e two", 6) == 0);
    TEST_CHECK(ed_reader_copy(&reader, (ed_byte){18}, part, 5) == 0);
    const ed_tree_sums line = ed_reader_locate(&reader, ED_SUM_BREAKS, 1);
    TEST_CHECK(line.of[ED_SUM_BYTES] == 14);
    // In the middle of a pair of UTF-16: before it.
    TEST_CHECK(ed_reader_locate(&reader, ED_SUM_UNITS, 15).of[ED_SUM_BYTES] == 14);
    TEST_CHECK(ed_document_destroy(document) == ED_OK);
}

static void place_after_the_end(void) {
    app_memory memory = {.allocations = 0};
    const ed_document *document = app_document(&memory, "abc", 4096);
    const ed_reader reader = ed_document_reader(document);
    (void)ed_reader_place(&reader, (ed_byte){4});
}

static void place_inside_a_letter(void) {
    app_memory memory = {.allocations = 0};
    const ed_document *document = app_document(&memory, "\xC3\xB1", 4096);
    const ed_reader reader = ed_document_reader(document);
    (void)ed_reader_place(&reader, (ed_byte){1});
}

static void misuse_stops_the_program(void) {
    TEST_CHECK_ASSERTS(place_after_the_end, "byte <=");
    TEST_CHECK_ASSERTS(place_inside_a_letter, "ed_utf8_is_tail");
}

int main(void) {
    static const test_case cases[] = {
        TEST_CASE(an_empty_text_has_one_place),
        TEST_CASE(a_copy_goes_over_the_pieces),
        TEST_CASE(misuse_stops_the_program),
    };
    return test_run(cases, sizeof(cases) / sizeof(cases[0]));
}

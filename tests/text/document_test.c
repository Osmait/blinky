#include "text/document.h"

#include "base/result.h"
#include "base/units.h"
#include "test.h"
#include "text/app.h"
#include "text/document_check.h"
#include "text/reader.h"

#include <stdbool.h>
#include <stddef.h>
#include <stdint.h>
#include <string.h>

static ed_document_options options_for(app_memory *memory, const char *text) {
    return (ed_document_options){
        .allocator = app_allocator(memory),
        .limits = {.text_bytes_max = 4096,
            .undo_records_max = 20,
            .edits_max = 1,
            .anchors_max = 64},
        .text = (const uint8_t *)text,
        .text_bytes = strlen(text),
    };
}

static void it_allocates_once_and_gives_all_back(void) {
    app_memory memory = {.allocations = 0};
    ed_document *document = app_document(&memory, "hello", 4096);
    for (uint32_t step = 0; step < 2000; step += 1) app_edit(document, 2, 3, "xy\n");
    TEST_CHECK(memory.allocations == 1);
    TEST_CHECK(ed_document_destroy(document) == ED_OK);
    TEST_CHECK(memory.alive == 0);
}

static void a_failed_allocation_leaves_nothing(void) {
    app_memory memory = {.fails_at = 1};
    const ed_document_options options = options_for(&memory, "hello");
    ed_document *document = NULL;
    TEST_CHECK(ed_document_create(&options, &document) == ED_OUT_OF_MEMORY);
    TEST_CHECK(document == NULL);
    TEST_CHECK(memory.alive == 0);

    memory = (app_memory){.fails_at = 2};
    TEST_CHECK(ed_document_create(&options, &document) == ED_OK);
    const uint64_t reserved = ed_document_reserved_bytes(document);
    TEST_CHECK(ed_document_reserve(document, 10000) == ED_OUT_OF_MEMORY);
    TEST_CHECK(ed_document_reserved_bytes(document) == reserved);
    TEST_CHECK(ed_document_reserve(document, 10000) == ED_OK);
    TEST_CHECK(ed_document_reserved_bytes(document) > reserved);
    document_check(document);
    TEST_CHECK(ed_document_destroy(document) == ED_OK);
    TEST_CHECK(memory.alive == 0);
}

static void the_limits_are_exact(void) {
    static char text[4098];
    (void)memset(text, 'a', sizeof(text) - 1U);
    app_memory memory = {.allocations = 0};
    ed_document_options options = options_for(&memory, text);
    ed_document *document = NULL;
    TEST_CHECK(ed_document_create(&options, &document) == ED_LIMIT_REACHED);
    TEST_CHECK(memory.alive == 0);
    options.text_bytes -= 1;
    TEST_CHECK(ed_document_create(&options, &document) == ED_OK);
    TEST_CHECK(ed_document_destroy(document) == ED_OK);
    options.limits.text_bytes_max = 0;
    TEST_CHECK(ed_document_create(&options, &document) == ED_LIMIT_REACHED);
    options.limits.text_bytes_max = UINT32_MAX;
    TEST_CHECK(ed_document_create(&options, &document) == ED_LIMIT_REACHED);

    static const ed_document_limits refused[] = {
        {.text_bytes_max = 4096, .undo_records_max = 0, .edits_max = 1, .anchors_max = 64},
        {.text_bytes_max = 4096, .undo_records_max = UINT32_MAX, .edits_max = 1, .anchors_max = 64},
        {.text_bytes_max = 4096, .undo_records_max = 1, .edits_max = 0, .anchors_max = 64},
        {.text_bytes_max = 4096, .undo_records_max = 1, .edits_max = UINT32_MAX, .anchors_max = 64},
        {.text_bytes_max = 4096, .undo_records_max = 1, .edits_max = 1, .anchors_max = 0},
        {.text_bytes_max = 4096, .undo_records_max = 1, .edits_max = 1, .anchors_max = UINT32_MAX},
        {.text_bytes_max = UINT64_MAX, .undo_records_max = 1, .edits_max = 1, .anchors_max = 64},
    };
    for (uint32_t index = 0; index < sizeof(refused) / sizeof(refused[0]); index += 1) {
        options.limits = refused[index];
        TEST_CHECK(ed_document_create(&options, &document) == ED_LIMIT_REACHED);
    }
    TEST_CHECK(memory.alive == 0);
}

static void a_document_grows_where_it_is(void) {
    app_memory memory = {.allocations = 0};
    ed_document *document = app_document(&memory, "hello", 4096);
    const ed_reader reader = ed_document_reader(document);
    const uint8_t *text = ed_reader_chunk_after(&reader, (ed_byte){0}).text;
    TEST_CHECK(ed_document_reserve(document, 100000) == ED_OK);
    const ed_reader after = ed_document_reader(document);
    TEST_CHECK(ed_reader_chunk_after(&after, (ed_byte){0}).text == text);
    static char long_text[60001];
    (void)memset(long_text, 'b', sizeof(long_text) - 1U);
    app_edit(document, 5, 5, long_text);
    document_check(document);
    TEST_CHECK(ed_document_destroy(document) == ED_OK);
    TEST_CHECK(memory.alive == 0);
}

typedef struct newline_sample {
    const char *text;
    bool is_pair;
    bool is_mixed;
    bool has_mark;
} newline_sample;

// The same answers as `PieceTreeTextBufferBuilder` of Monaco.
static void the_line_ending_is_the_one_of_the_majority(void) {
    static const newline_sample samples[] = {
        {"", false, false, false},
        {"a\nb", false, false, false},
        {"a\r\nb", true, false, false},
        {"a\r\nb\nc", false, true, false},
        {"a\r\nb\nc\r\n", true, true, false},
        {"a\rb", true, true, false},
        {"\xEF\xBB\xBF"
         "a\r\n",
            true, false, true},
    };
    for (uint32_t index = 0; index < sizeof(samples) / sizeof(samples[0]); index += 1) {
        const newline_sample *sample = &samples[index];
        app_memory memory = {.allocations = 0};
        ed_document *document = app_document(&memory, sample->text, 4096);
        TEST_CHECK(document->newline_is_pair == sample->is_pair);
        TEST_CHECK(document->newline_is_mixed == sample->is_mixed);
        TEST_CHECK(document->has_mark == sample->has_mark);
        TEST_CHECK(ed_document_destroy(document) == ED_OK);
    }
}

static void a_bad_file_is_refused_or_repaired(void) {
    app_memory memory = {.allocations = 0};
    ed_document_options options = options_for(&memory, "a\xFF\xF0\x9F z");
    ed_document *document = NULL;
    TEST_CHECK(ed_document_create(&options, &document) == ED_INVALID);
    TEST_CHECK(memory.alive == 0);
    options.replaces_invalid = true;
    TEST_CHECK(ed_document_create(&options, &document) == ED_OK);
    const ed_reader reader = ed_document_reader(document);
    app_text_check(&reader, "a\xEF\xBF\xBD\xEF\xBF\xBD z");
    TEST_CHECK(ed_document_destroy(document) == ED_OK);
}

// Section 10 of the plan: at most 64 KiB.
static void an_empty_document_is_small(void) {
    app_memory memory = {.allocations = 0};
    const ed_document_options options = {
        .allocator = app_allocator(&memory),
        .limits = {.text_bytes_max = 4096,
            .undo_records_max = 256,
            .edits_max = 16,
            .anchors_max = 64},
    };
    ed_document *document = NULL;
    TEST_CHECK(ed_document_create(&options, &document) == ED_OK);
#ifndef TEST_SANITIZED
    TEST_CHECK(ed_document_reserved_bytes(document) <= 65536);
#endif
    TEST_CHECK(ed_document_destroy(document) == ED_OK);
}

int main(void) {
    static const test_case cases[] = {
        TEST_CASE(it_allocates_once_and_gives_all_back),
        TEST_CASE(a_failed_allocation_leaves_nothing),
        TEST_CASE(the_limits_are_exact),
        TEST_CASE(a_document_grows_where_it_is),
        TEST_CASE(the_line_ending_is_the_one_of_the_majority),
        TEST_CASE(a_bad_file_is_refused_or_repaired),
        TEST_CASE(an_empty_document_is_small),
    };
    return test_run(cases, sizeof(cases) / sizeof(cases[0]));
}

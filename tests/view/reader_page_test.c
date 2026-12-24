// The page of text of a screen reader, against what Monaco gives, and with wrapping and hidden
// lines against rows that are counted one by one.
#include "view/reader_page.h"

#include "base/arena.h"
#include "base/result.h"
#include "base/units.h"
#include "edit/rows.h"
#include "json.h"
#include "test.h"
#include "text/app.h"
#include "text/blocks.h"
#include "text/document.h"
#include "text/marks.h"
#include "text/reader.h"
#include "view/line_walk.h"
#include "view/projection.h"
#include "view/spans.h"

#include <stdalign.h>
#include <stdbool.h>
#include <stddef.h>
#include <stdint.h>
#include <stdio.h>
#include <string.h>

#define NARROW 16U
#define TEXT_MAX 4096U
#define RECORD_BYTES_MAX 16384U
#define NODES_MAX 64U
#define GAP "\xE2\x80\xA6" // What Monaco writes for the pages that it skips.

static alignas(BK_ARENA_ALIGNMENT_BYTES_MAX) uint8_t memory_of_view[1U << 20U];
static app_memory memory;
static bk_document *document;
static bk_projection projection;

static void view_open(const char *text, uint32_t letters) {
    memory = (app_memory){.allocations = 0};
    document = app_document(&memory, text, 65536);
    bk_arena arena = bk_arena_open(memory_of_view, sizeof(memory_of_view));
    const bk_projection_limits limits = {
        .spans_max = 1024, .zones_max = 8, .tall_max = 4, .hints_max = 4, .hint_text_max = 256};
    projection = bk_projection_create(&arena, &limits);
    const bk_line_rules rules = {
        .widths = {.narrow = NARROW, .wide = 2U * NARROW, .control = NARROW, .tab_size = 4},
        .row_width = (uint64_t)letters * NARROW};
    TEST_CHECK(bk_projection_attach(&projection, document, &rules) == BK_OK);
}

static void view_close(void) {
    bk_projection_detach(&projection);
    TEST_CHECK(bk_document_destroy(document) == BK_OK);
}

static uint32_t number(const json *record, uint32_t node) {
    int64_t value = 0;
    TEST_CHECK(json_integer(record, node, &value));
    TEST_CHECK(value >= 0 && value <= UINT32_MAX);
    return (uint32_t)value;
}

static void record_check(const json *record) {
    static char text[TEXT_MAX];
    static char value[TEXT_MAX];
    static char made[TEXT_MAX];
    const uint32_t bytes = json_text(record, json_member(record, 0, "text"), text, TEXT_MAX);
    const uint32_t expected = json_text(record, json_member(record, 0, "value"), value, TEXT_MAX);
    TEST_CHECK(bytes < TEXT_MAX && expected < TEXT_MAX);
    text[bytes] = '\0';
    const uint32_t list = json_member(record, 0, "selection");
    const uint32_t anchor = number(record, json_item(record, list, 0));
    const uint32_t place = number(record, json_item(record, list, 1));
    const bk_mark_range selection = {
        .start = anchor < place ? anchor : place, .end = anchor < place ? place : anchor};
    view_open(text, 0);
    const bk_reader_page page = bk_reader_page_of(
        &projection, selection, number(record, json_member(record, 0, "rows")));
    const bool has_gap = page.skipped.start < page.skipped.end;
    const int written = snprintf(made, sizeof(made), "%.*s%s%.*s",
        (int)(page.skipped.start - page.text.start), &text[page.text.start], has_gap ? GAP : "",
        (int)(page.text.end - page.skipped.end), &text[page.skipped.end]);
    TEST_CHECK(written == (int)expected && memcmp(made, value, expected) == 0);
    TEST_CHECK(page.rows_before == number(record, json_member(record, 0, "before")));
    const uint32_t skipped = has_gap ? page.skipped.end - page.skipped.start - 3U : 0;
    const uint32_t first = selection.start - page.text.start;
    const uint32_t last = selection.end - page.text.start - skipped;
    TEST_CHECK(number(record, json_member(record, 0, "start")) == (anchor <= place ? first : last));
    TEST_CHECK(number(record, json_member(record, 0, "end")) == (anchor <= place ? last : first));
    view_close();
}

static void the_pages_of_monaco(void) {
    static char record_text[RECORD_BYTES_MAX];
    static json_node nodes[NODES_MAX];
    FILE *file = fopen(TEST_PARITY_FOLDER "/recorded/reader.jsonl", "r");
    TEST_CHECK(file != NULL);
    uint32_t count = 0;
    while (fgets(record_text, sizeof(record_text), file) != NULL) {
        json record = {.text = record_text,
            .text_bytes = (uint32_t)strlen(record_text),
            .nodes = nodes,
            .nodes_max = NODES_MAX};
        TEST_CHECK(json_parse(&record));
        record_check(&record);
        count += 1;
    }
    TEST_CHECK(fclose(file) == 0);
    TEST_CHECK(count == 1500);
}

// `SimplePagedScreenReaderStrategy`, `page`: from L1 to L21, with ten rows in each page.
static void the_tests_of_monaco(void) {
    static const char text[] =
        "L1\nL2\nL3\nL4\nL5\nL6\nL7\nL8\nL9\nL10\nL11\nL12\nL13\nL14\nL15\nL16\n"
        "L17\nL18\nL19\nL20\nL21";
    static const uint32_t cases[][4] = {
        // The cursor, where its page starts and ends, and the rows before.
        {0, 0, 31, 0},
        {31, 31, 71, 0},
        {35, 31, 71, 1},
        {71, 71, 74, 0},
    };
    view_open(text, 0);
    for (uint32_t index = 0; index < sizeof(cases) / sizeof(cases[0]); index += 1) {
        const uint32_t *one = cases[index];
        const bk_mark_range cursor = {.start = one[0], .end = one[0]};
        const bk_reader_page page = bk_reader_page_of(&projection, cursor, 10);
        TEST_CHECK(page.text.start == one[1] && page.text.end == one[2]);
        TEST_CHECK(page.rows_before == one[3]);
        TEST_CHECK(page.skipped.start == page.skipped.end);
        TEST_CHECK(!page.is_last_line_empty);
    }
    view_close();
}

// Every selection of a text whose rows are counted one by one.
static void every_selection_check(uint32_t page_rows) {
    const bk_reader reader = bk_document_reader(document);
    const uint32_t bytes = bk_reader_end(&reader).of[BK_SUM_BYTES];
    while (bk_projection_step(&projection)) {
    }
    const uint32_t rows = bk_projection_rows(&projection);
    uint32_t starts[64];
    TEST_CHECK(rows < 64);
    for (uint32_t row = 0; row < rows; row += 1) {
        starts[row] = row == 0 ? 0
                               : bk_projection_text_at(&projection, (bk_view_place){.row = row}).at;
    }
    for (uint32_t row = rows; row < 64; row += 1) starts[row] = bytes;
    for (uint32_t first = 0; first <= bytes; first += 1) {
        for (uint32_t last = first; last <= bytes; last += 1) {
            const uint32_t from =
                bk_projection_place_of(&projection, (bk_byte){first}, BK_AFFINITY_NONE).row;
            const uint32_t to =
                bk_projection_place_of(&projection, (bk_byte){last}, BK_AFFINITY_NONE).row;
            const uint32_t start = from - (from % page_rows);
            const uint32_t end = to - (to % page_rows) + page_rows;
            const bk_mark_range selection = {.start = first, .end = last};
            const bk_reader_page page = bk_reader_page_of(&projection, selection, page_rows);
            TEST_CHECK(page.rows_before == from - start);
            TEST_CHECK(page.text.start == starts[start]);
            // Lines that are hidden at the end of a page may be selected too.
            TEST_CHECK(page.text.end == (starts[end] > last ? starts[end] : last));
            const bool has_gap = end - start > 2U * page_rows;
            TEST_CHECK(has_gap == (page.skipped.start < page.skipped.end));
            if (!has_gap) continue;
            TEST_CHECK(page.skipped.start == starts[start + page_rows]);
            TEST_CHECK(page.skipped.end == starts[end - page_rows]);
        }
    }
}

static void pages_are_of_rows(void) {
    for (uint32_t page_rows = 1; page_rows < 6; page_rows += 1) {
        view_open("aaaa bbbb cccc\n\ndd\nee ff gg hh\nii\n\njj kk ll", 5);
        every_selection_check(page_rows);
        TEST_CHECK(bk_projection_hide(&projection, (bk_line){2}, 2, BK_HIDDEN_BY_APP) == BK_OK);
        every_selection_check(page_rows);
        view_close();
    }
}

static void the_empty_line_at_the_end(void) {
    view_open("one\n", 0);
    bk_reader_page page = bk_reader_page_of(&projection, (bk_mark_range){.start = 4, .end = 4}, 10);
    TEST_CHECK(page.is_last_line_empty);
    TEST_CHECK(page.text.start == 0 && page.text.end == 4);
    page = bk_reader_page_of(&projection, (bk_mark_range){.start = 3, .end = 3}, 10);
    TEST_CHECK(!page.is_last_line_empty);
    view_close();
    view_open("one", 0);
    page = bk_reader_page_of(&projection, (bk_mark_range){.start = 3, .end = 3}, 10);
    TEST_CHECK(!page.is_last_line_empty);
    view_close();
    view_open("", 0);
    page = bk_reader_page_of(&projection, (bk_mark_range){.start = 0, .end = 0}, UINT32_MAX);
    TEST_CHECK(page.is_last_line_empty && page.text.end == 0 && page.rows_before == 0);
    view_close();
}

static uint32_t row_at(uint32_t place) {
    return bk_projection_place_of(&projection, (bk_byte){place}, BK_AFFINITY_NONE).row;
}

// Lines of 60 letters in rows of 5, and lines of one. Nobody measured them, so each selection finds
// other rows, and it is always in its page.
static void a_guess_has_the_selection_inside(void) {
    static char text[40001];
    test_random random = {.state = 9};
    for (uint32_t turn = 0; turn < 300; turn += 1) {
        uint32_t bytes = 0;
        while (bytes < 40000U) {
            const uint32_t letters = test_random_next(&random) % 4U == 0 ? 60U : 1U;
            for (uint32_t at = 0; at < letters && bytes < 40000U; at += 1) text[bytes++] = 'x';
            if (bytes < 40000U) text[bytes++] = '\n';
        }
        view_open(text, 5);
        for (uint32_t each = 0; each < 6; each += 1) {
            const uint32_t first = test_random_next(&random) % 40001U;
            const uint32_t rest = 40001U - first;
            const uint32_t size = test_random_next(&random) % (each % 2U == 0 ? 2U : rest);
            const bk_mark_range selection = {.start = first, .end = first + size % rest};
            const uint32_t page_rows = 1U + test_random_next(&random) % 40U;
            const bk_reader_page page = bk_reader_page_of(&projection, selection, page_rows);
            TEST_CHECK(page.text.start <= selection.start && page.text.end >= selection.end);
            TEST_CHECK(page.skipped.start >= selection.start);
            TEST_CHECK(page.skipped.start <= page.skipped.end);
            TEST_CHECK(page.skipped.end <= selection.end);
        }
        view_close();
    }
}

// The same text, with pages that are as `docs/budgets/view.md` says: what an answer has is true,
// and the same question has the same answer (#66).
static void a_page_is_the_one_of_its_rows(void) {
    static char text[40001];
    test_random random = {.state = 11};
    uint32_t bytes = 0;
    for (uint32_t line = 0; bytes < 39000U; line += 1) {
        const uint32_t letters = line % 8U == 0 ? 300U : 20U;
        for (uint32_t at = 0; at < letters; at += 1) text[bytes++] = at % 6U == 5U ? ' ' : 'x';
        text[bytes++] = '\n';
    }
    text[bytes] = '\0';
    for (uint32_t turn = 0; turn < 100; turn += 1) {
        view_open(text, 40);
        const uint32_t place = test_random_next(&random) % (bytes - 4000U);
        const uint32_t size = turn % 2U == 0 ? 0 : test_random_next(&random) % 4000U;
        const bk_mark_range selection = {.start = place, .end = place + size};
        const bk_reader_page page = bk_reader_page_of(&projection, selection, 10);
        const bk_reader_page again = bk_reader_page_of(&projection, selection, 10);
        TEST_CHECK(again.rows_before == page.rows_before);
        TEST_CHECK(again.text.start == page.text.start && again.text.end == page.text.end);
        TEST_CHECK(again.skipped.start == page.skipped.start);
        TEST_CHECK(again.skipped.end == page.skipped.end);
        const uint32_t first = row_at(page.text.start);
        TEST_CHECK(first % 10U == 0);
        TEST_CHECK(row_at(place) - first == page.rows_before);
        TEST_CHECK((row_at(page.text.end) - first) % 10U == 0);
        if (size == 0) TEST_CHECK(row_at(page.text.end) - first == 10U);
        view_close();
    }
}

static void a_page_without_rows(void) {
    view_open("one", 0);
    (void)bk_reader_page_of(&projection, (bk_mark_range){.start = 0, .end = 0}, 0);
}

static void misuse_stops_the_program(void) {
    TEST_CHECK_ASSERTS(a_page_without_rows, "page_rows > 0");
}

int main(void) {
    static const test_case cases[] = {
        TEST_CASE(the_pages_of_monaco),
        TEST_CASE(the_tests_of_monaco),
        TEST_CASE(pages_are_of_rows),
        TEST_CASE(the_empty_line_at_the_end),
        TEST_CASE(a_guess_has_the_selection_inside),
        TEST_CASE(a_page_is_the_one_of_its_rows),
        TEST_CASE(misuse_stops_the_program),
    };
    return test_run(cases, sizeof(cases) / sizeof(cases[0]));
}

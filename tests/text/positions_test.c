#include "text/positions.h"

#include "base/result.h"
#include "base/tree_nodes.h"
#include "base/units.h"
#include "test.h"
#include "text/app.h"
#include "text/blocks.h"
#include "text/document.h"
#include "text/reader.h"

#include <stdbool.h>
#include <stddef.h>
#include <stdint.h>
#include <string.h>

#define LETTERS 80U

static const char *const letters[] = {
    "a", "b", "\n", "\xC3\xB1", "\xE4\xBD\xA0", "\xF0\x9F\x98\x80"};

// How much a letter adds to a column.
static uint32_t letter_units(const char *letter, ed_encoding encoding) {
    const uint32_t bytes = (uint32_t)strlen(letter);
    if (encoding == ED_ENCODING_UTF8) return bytes;
    return encoding == ED_ENCODING_UTF16 && bytes == 4 ? 2U : 1U;
}

// Goes over the text letter by letter, and asks for every column of every line, and two more.
static void encoding_check(
    const ed_reader *reader, const char *const *text, uint32_t count, ed_encoding encoding) {
    ed_position now = {.line = {0}, .column = 0};
    uint32_t byte = 0;
    for (uint32_t index = 0; index <= count; index += 1) {
        const bool is_end = index == count || text[index][0] == '\n';
        // After the last column there are more, and all of them are the last one.
        const uint32_t units = is_end ? 3U : letter_units(text[index], encoding);
        for (uint32_t inside = 0; inside < units; inside += 1) {
            const ed_position asked = {.line = now.line, .column = now.column + inside};
            const ed_tree_sums place = ed_position_find(reader, asked, encoding);
            TEST_CHECK(place.of[ED_SUM_BYTES] == byte);
            const ed_position back = ed_position_of(reader, &place, encoding);
            TEST_CHECK(back.line.at == now.line.at);
            TEST_CHECK(back.column == now.column);
        }
        if (index == count) break;
        byte += (uint32_t)strlen(text[index]);
        now.column += letter_units(text[index], encoding);
        if (is_end) now = (ed_position){.line = {now.line.at + 1U}, .column = 0};
    }
    TEST_CHECK(ed_line_count(reader) == now.line.at + 1U);
    const ed_position after = {.line = {now.line.at + 1U}, .column = 0};
    TEST_CHECK(ed_position_find(reader, after, encoding).of[ED_SUM_BYTES] == byte);
}

static void units_check(const ed_reader *reader, const char *const *text, uint32_t count) {
    uint32_t unit = 0;
    uint32_t byte = 0;
    for (uint32_t index = 0; index < count; index += 1) {
        const uint32_t units = letter_units(text[index], ED_ENCODING_UTF16);
        for (uint32_t inside = 0; inside < units; inside += 1) {
            const ed_tree_sums place = ed_unit_find(reader, (ed_unit){unit + inside});
            TEST_CHECK(place.of[ED_SUM_BYTES] == byte);
        }
        unit += units;
        byte += (uint32_t)strlen(text[index]);
    }
    TEST_CHECK(ed_unit_find(reader, (ed_unit){unit}).of[ED_SUM_BYTES] == byte);
    TEST_CHECK(ed_unit_find(reader, (ed_unit){UINT32_MAX}).of[ED_SUM_BYTES] == byte);
}

static void every_position_equals_a_simple_version(void) {
    test_random random = {.state = 8};
    for (uint32_t round = 0; round < 300; round += 1) {
        const char *text[LETTERS];
        const uint32_t count = test_random_next(&random) % LETTERS;
        app_memory memory = {.allocations = 0};
        ed_document *document = app_document(&memory, "", 4096);
        // From the last letter to the first one, so that there are many pieces.
        for (uint32_t index = count; index > 0; index -= 1) {
            text[index - 1U] = letters[test_random_next(&random) % 6U];
            app_edit(document, 0, 0, text[index - 1U]);
        }
        const ed_reader reader = ed_document_reader(document);
        encoding_check(&reader, text, count, ED_ENCODING_UTF8);
        encoding_check(&reader, text, count, ED_ENCODING_UTF16);
        encoding_check(&reader, text, count, ED_ENCODING_UTF32);
        units_check(&reader, text, count);
        TEST_CHECK(ed_document_destroy(document) == ED_OK);
    }
}

static void line_that_does_not_exist(void) {
    app_memory memory = {.allocations = 0};
    const ed_document *document = app_document(&memory, "a\n", 4096);
    const ed_reader reader = ed_document_reader(document);
    (void)ed_line_start(&reader, (ed_line){2});
}

static void misuse_stops_the_program(void) {
    TEST_CHECK_ASSERTS(line_that_does_not_exist, "line.at < ed_line_count");
}

int main(void) {
    static const test_case cases[] = {
        TEST_CASE(every_position_equals_a_simple_version),
        TEST_CASE(misuse_stops_the_program),
    };
    return test_run(cases, sizeof(cases) / sizeof(cases[0]));
}

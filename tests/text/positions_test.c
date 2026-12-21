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
static uint32_t letter_units(const char *letter, bk_encoding encoding) {
    const uint32_t bytes = (uint32_t)strlen(letter);
    if (encoding == BK_ENCODING_UTF8) return bytes;
    return encoding == BK_ENCODING_UTF16 && bytes == 4 ? 2U : 1U;
}

// Goes over the text letter by letter, and asks for every column of every line, and two more.
static void encoding_check(
    const bk_reader *reader, const char *const *text, uint32_t count, bk_encoding encoding) {
    bk_position now = {.line = {0}, .column = 0};
    uint32_t byte = 0;
    for (uint32_t index = 0; index <= count; index += 1) {
        const bool is_end = index == count || text[index][0] == '\n';
        // After the last column there are more, and all of them are the last one.
        const uint32_t units = is_end ? 3U : letter_units(text[index], encoding);
        for (uint32_t inside = 0; inside < units; inside += 1) {
            const bk_position asked = {.line = now.line, .column = now.column + inside};
            const bk_tree_sums place = bk_position_find(reader, asked, encoding);
            TEST_CHECK(place.of[BK_SUM_BYTES] == byte);
            const bk_position back = bk_position_of(reader, &place, encoding);
            TEST_CHECK(back.line.at == now.line.at);
            TEST_CHECK(back.column == now.column);
        }
        if (index == count) break;
        byte += (uint32_t)strlen(text[index]);
        now.column += letter_units(text[index], encoding);
        if (is_end) now = (bk_position){.line = {now.line.at + 1U}, .column = 0};
    }
    TEST_CHECK(bk_line_count(reader) == now.line.at + 1U);
    const bk_position after = {.line = {now.line.at + 1U}, .column = 0};
    TEST_CHECK(bk_position_find(reader, after, encoding).of[BK_SUM_BYTES] == byte);
}

static void units_check(const bk_reader *reader, const char *const *text, uint32_t count) {
    uint32_t unit = 0;
    uint32_t byte = 0;
    for (uint32_t index = 0; index < count; index += 1) {
        const uint32_t units = letter_units(text[index], BK_ENCODING_UTF16);
        for (uint32_t inside = 0; inside < units; inside += 1) {
            const bk_tree_sums place = bk_unit_find(reader, (bk_unit){unit + inside});
            TEST_CHECK(place.of[BK_SUM_BYTES] == byte);
        }
        unit += units;
        byte += (uint32_t)strlen(text[index]);
    }
    TEST_CHECK(bk_unit_find(reader, (bk_unit){unit}).of[BK_SUM_BYTES] == byte);
    TEST_CHECK(bk_unit_find(reader, (bk_unit){UINT32_MAX}).of[BK_SUM_BYTES] == byte);
}

#define RANGE_LETTERS 10U
#define ENTRIES_MAX 128U

// A position that somebody may ask for, and the closest places at its two sides.
typedef struct entry {
    bk_position asked;
    uint32_t before;
    uint32_t after;
} entry;

static uint32_t entries_fill(
    entry *entries, const char *const *text, uint32_t count, bk_encoding encoding) {
    bk_position now = {.line = {0}, .column = 0};
    uint32_t byte = 0;
    uint32_t used = 0;
    for (uint32_t index = 0; index <= count; index += 1) {
        const bool is_end = index == count || text[index][0] == '\n';
        const uint32_t bytes = index == count ? 0U : (uint32_t)strlen(text[index]);
        const uint32_t units = is_end ? 3U : letter_units(text[index], encoding);
        for (uint32_t inside = 0; inside < units; inside += 1) {
            TEST_CHECK(used < ENTRIES_MAX);
            entries[used] = (entry){.asked = {.line = now.line, .column = now.column + inside},
                .before = byte,
                .after = byte + (inside == 0 || is_end ? 0U : bytes)};
            used += 1;
        }
        byte += bytes;
        now.column += units;
        if (is_end) now = (bk_position){.line = {now.line.at + 1U}, .column = 0};
    }
    return used;
}

// Every pair of positions, also the ones that are the wrong way around.
static void ranges_check(
    const bk_reader *reader, const char *const *text, uint32_t count, bk_encoding encoding) {
    entry entries[ENTRIES_MAX];
    const uint32_t used = entries_fill(entries, text, count, encoding);
    for (uint32_t first = 0; first < used; first += 1) {
        for (uint32_t second = 0; second < used; second += 1) {
            const entry *low = &entries[first < second ? first : second];
            const entry *high = &entries[first < second ? second : first];
            const bk_range asked = {.start = entries[first].asked, .end = entries[second].asked};
            const bk_places found = bk_range_find(reader, &asked, encoding);
            TEST_CHECK(found.start.of[BK_SUM_BYTES] == low->before);
            // A range without letters does not get any.
            const uint32_t end = first == second ? high->before : high->after;
            TEST_CHECK(found.end.of[BK_SUM_BYTES] == end);
            const bk_tree_sums same = bk_reader_place(reader, (bk_byte){end});
            TEST_CHECK(memcmp(&found.end, &same, sizeof(same)) == 0);
        }
    }
    const bk_range all = {.start = {.column = 0}, .end = {.line = {UINT32_MAX}}};
    const bk_places found = bk_range_find(reader, &all, encoding);
    TEST_CHECK(found.end.of[BK_SUM_BYTES] == bk_reader_end(reader).of[BK_SUM_BYTES]);
}

static void every_range_covers_whole_letters(void) {
    test_random random = {.state = 9};
    for (uint32_t round = 0; round < 60; round += 1) {
        const char *text[RANGE_LETTERS];
        const uint32_t count = test_random_next(&random) % RANGE_LETTERS;
        app_memory memory = {.allocations = 0};
        bk_document *document = app_document(&memory, "", 4096);
        for (uint32_t index = count; index > 0; index -= 1) {
            text[index - 1U] = letters[test_random_next(&random) % 6U];
            app_edit(document, 0, 0, text[index - 1U]);
        }
        const bk_reader reader = bk_document_reader(document);
        ranges_check(&reader, text, count, BK_ENCODING_UTF8);
        ranges_check(&reader, text, count, BK_ENCODING_UTF16);
        ranges_check(&reader, text, count, BK_ENCODING_UTF32);
        TEST_CHECK(bk_document_destroy(document) == BK_OK);
    }
}

static void every_position_equals_a_simple_version(void) {
    test_random random = {.state = 8};
    for (uint32_t round = 0; round < 300; round += 1) {
        const char *text[LETTERS];
        const uint32_t count = test_random_next(&random) % LETTERS;
        app_memory memory = {.allocations = 0};
        bk_document *document = app_document(&memory, "", 4096);
        // From the last letter to the first one, so that there are many pieces.
        for (uint32_t index = count; index > 0; index -= 1) {
            text[index - 1U] = letters[test_random_next(&random) % 6U];
            app_edit(document, 0, 0, text[index - 1U]);
        }
        const bk_reader reader = bk_document_reader(document);
        encoding_check(&reader, text, count, BK_ENCODING_UTF8);
        encoding_check(&reader, text, count, BK_ENCODING_UTF16);
        encoding_check(&reader, text, count, BK_ENCODING_UTF32);
        units_check(&reader, text, count);
        TEST_CHECK(bk_document_destroy(document) == BK_OK);
    }
}

static void line_that_does_not_exist(void) {
    app_memory memory = {.allocations = 0};
    const bk_document *document = app_document(&memory, "a\n", 4096);
    const bk_reader reader = bk_document_reader(document);
    (void)bk_line_start(&reader, (bk_line){2});
}

static void misuse_stops_the_program(void) {
    TEST_CHECK_ASSERTS(line_that_does_not_exist, "line.at < bk_line_count");
}

// `PositionOffsetTransformer` and `TextLength.ofText`: where each unit of UTF-16 is, and how many
// lines and units after the last break a text has. There is no half of a letter in a document.
static void the_places_of_monaco(void) {
    static const char text[] = "123456\nabcdef\nghijkl\nmnopqr";
    app_memory memory = {.allocations = 0};
    bk_document *document = app_document(&memory, text, 4096);
    bk_reader reader = bk_document_reader(document);
    for (uint32_t unit = 0; unit < sizeof(text); unit += 1) {
        const bk_tree_sums place = bk_unit_find(&reader, (bk_unit){unit});
        const bk_position position = bk_position_of(&reader, &place, BK_ENCODING_UTF16);
        TEST_CHECK(position.line.at == unit / 7U);
        TEST_CHECK(position.column == unit % 7U);
        const bk_tree_sums again = bk_position_find(&reader, position, BK_ENCODING_UTF16);
        TEST_CHECK(again.of[BK_SUM_UNITS] == unit);
    }
    TEST_CHECK(bk_document_destroy(document) == BK_OK);
    static const struct {
        const char *text;
        uint32_t line;
        uint32_t column;
    } lengths[] = {
        {"", 0, 0},
        {"abc", 0, 3},
        {"\xF0\x9F\x98\x80", 0, 2},
        {"a\xF0\x9F\x98\x80\xF0\x9D\x84\x9E"
         "b",
            0, 6},
        {"e\xCC\x81", 0, 2},
        {"\xF0\x9F\x98\x80\nx", 1, 1},
        {"x\n\xF0\x9F\x98\x80\xF0\x9D\x84\x9E", 1, 4},
        {"\xF0\x9F\x98\x80\n\xF0\x9D\x84\x9E\n", 2, 0},
    };
    for (uint32_t row = 0; row < sizeof(lengths) / sizeof(lengths[0]); row += 1) {
        document = app_document(&memory, lengths[row].text, 4096);
        reader = bk_document_reader(document);
        const bk_tree_sums end = bk_reader_end(&reader);
        const bk_position position = bk_position_of(&reader, &end, BK_ENCODING_UTF16);
        TEST_CHECK(position.line.at == lengths[row].line);
        TEST_CHECK(position.column == lengths[row].column);
        TEST_CHECK(bk_document_destroy(document) == BK_OK);
    }
}

int main(void) {
    static const test_case cases[] = {
        TEST_CASE(every_position_equals_a_simple_version),
        TEST_CASE(every_range_covers_whole_letters),
        TEST_CASE(misuse_stops_the_program),
        TEST_CASE(the_places_of_monaco),
    };
    return test_run(cases, sizeof(cases) / sizeof(cases[0]));
}

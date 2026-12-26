#include "language/grow_ranges.h"

#include "base/units.h"
#include "edit/moves.h"
#include "language/bracket_world.h"
#include "rules/language.h"
#include "test.h"
#include "text/document.h"
#include "text/reader.h"

#include <stdbool.h>
#include <stdint.h>
#include <string.h>

static bracket_world self;
static bk_grow_range room[BK_GROW_ROOM];
static const bk_grow_options all = {.has_lines = true, .has_subwords = true};

static bool is_of_word(char letter) {
    const bool is_letter = (letter >= 'a' && letter <= 'z') || (letter >= 'A' && letter <= 'Z');
    const bool is_digit = letter >= '0' && letter <= '9';
    return is_letter || is_digit || letter == '_' || letter == '-';
}

// As Monaco writes a place, with both numbers from one: `1,2` and the mark after it.
static const char *place_check(const bk_reader *reader, uint32_t place, const char *at) {
    uint32_t line = 0;
    while (bk_reader_line(reader, (bk_line){line}).end < place) line += 1;
    const uint32_t column = place - bk_reader_line(reader, (bk_line){line}).start;
    const uint32_t numbers[] = {line + 1U, column + 1U};
    for (uint32_t number = 0; number < 2U; number += 1) {
        uint32_t read = 0;
        for (; *at >= '0' && *at <= '9'; at += 1) read = (read * 10U) + (uint32_t)(*at - '0');
        TEST_CHECK(read == numbers[number]);
        at += 1;
    }
    return at;
}

static void check(const bk_grow_place *place, const char *expected) {
    const bk_grow_ranges ranges = bk_grow_ranges_find(place, room);
    const char *at = expected;
    for (uint32_t index = 0; index < ranges.count; index += 1) {
        at = place_check(place->moves->reader, ranges.of[index].start, at);
        at = place_check(place->moves->reader, ranges.of[index].end, at);
    }
    TEST_CHECK(*at == 0);
}

// The ranges around a place, which has its line and its column from one.
static void ranges_are(const char *text, uint32_t line, uint32_t column, bk_grow_options options,
    const char *expected) {
    bracket_world_open(&self, text, 1000);
    TEST_CHECK(bracket_world_run(&self));
    const bk_reader reader = bk_document_reader(self.document);
    const bk_moves moves = {.reader = &reader, .tab_size = 4};
    const uint32_t from = bk_reader_line(&reader, (bk_line){line - 1U}).start;
    const uint32_t at = from + column - 1U;
    uint32_t start = at;
    uint32_t end = at;
    while (start > from && is_of_word(text[start - 1U])) start -= 1;
    while (is_of_word(text[end])) end += 1;
    const bk_word word = {.start = start - from, .end = end - from};
    const bk_grow_place place = {.moves = &moves,
        .spot = {.line = {line - 1U}, .column = column - 1U},
        .word = start < end ? &word : NULL,
        .text = {.text = (const uint8_t *)&text[from], .size = (uint32_t)strlen(&text[from])},
        .pairs = &self.pairs,
        .options = options};
    check(&place, expected);
    bracket_world_close(&self);
}

// `getRangesToPosition` of `smartSelect.test.ts`, from the inside out. Some come twice, as there.
static void the_cases_of_monaco(void) {
    ranges_are("function a(bar, foo){\n\tif (bar) {\n\t\treturn (bar + (2 * foo))\n\t}\n}", 3, 20,
        all,
        "3,18-3,25 3,17-3,26 3,11-3,26 3,10-3,27 3,3-3,27 3,1-3,27 2,12-4,2 2,11-4,3 2,2-4,3 "
        "2,1-4,3 2,1-4,3 1,22-5,1 1,21-5,2 1,1-5,2 ");
    ranges_are("function a(bar, foo){\n\tif (bar) {\n\n\t}\n}", 3, 1, all,
        "2,12-4,2 2,11-4,3 2,2-4,3 2,1-4,3 2,1-4,3 1,22-5,1 1,21-5,2 1,1-5,2 ");
    ranges_are("function a(bar, foo){\n\tif (bar) {\n \n\t}\n}", 3, 1, all,
        "3,1-3,2 3,1-3,2 2,12-4,2 2,11-4,3 2,2-4,3 2,1-4,3 2,1-4,3 1,22-5,1 1,21-5,2 1,1-5,2 ");
    ranges_are(" [ ]\n { } \n( ) ", 2, 3, all, "2,3-2,4 2,2-2,5 2,1-2,6 1,1-3,5 ");
    ranges_are(" [] \n { } \n  ( ) ", 1, 3, all, "1,3-1,3 1,2-1,4 1,1-1,5 1,1-3,7 ");
    ranges_are("  [] \n { } \nselectthis( ) ", 3, 11, all, "3,1-3,11 3,1-3,14 3,1-3,15 1,1-3,15 ");
}

static void with_the_options(void) {
    const bk_grow_options no_lines = {.has_subwords = true};
    ranges_are("aaa\n\tbbb\n", 2, 3, all, "2,2-2,5 2,1-2,5 1,1-3,1 ");
    ranges_are("aaa\n\tbbb\n", 2, 3, no_lines, "2,2-2,5 1,1-3,1 ");
    const bk_grow_options no_subwords = {.has_lines = true};
    ranges_are("fooBar", 1, 2, no_subwords, "1,1-1,7 ");
    ranges_are("foo_Ba", 1, 2, no_subwords, "1,1-1,7 ");
    ranges_are("foo-Ba", 1, 2, no_subwords, "1,1-1,7 ");
}

// The bracket selections, without the word that Monaco does not ask for there.
static void brackets(void) {
    const bk_grow_options none = {.has_lines = false};
    ranges_are("()", 1, 2, none, "1,2-1,2 1,1-1,3 ");
    ranges_are("[[[]()]]", 1, 6, none, "1,6-1,6 1,5-1,7 1,3-1,7 1,2-1,8 1,1-1,9 ");
    ranges_are("[[[]()]]", 1, 9, none, "1,1-1,9 ");
    ranges_are("[[[]()]]", 1, 1, none, "1,1-1,9 ");
    ranges_are("[[[]()]]", 1, 2, none, "1,2-1,8 1,1-1,9 ");
    ranges_are("[[[]()]]", 1, 8, none, "1,2-1,8 1,1-1,9 ");
    ranges_are(
        "for(a of b){\n  foo();\n}", 2, 7, none, "2,7-2,7 2,6-2,8 1,13-3,1 1,12-3,2 1,1-3,2 ");
    ranges_are(
        "for(a of b)\n{\n  foo();\n}", 3, 7, none, "3,7-3,7 3,6-3,8 2,2-4,1 2,1-4,2 1,1-4,2 ");
}

static void parts_of_words(void) {
    static const struct {
        const char *text;
        uint32_t column;
        const char *expected;
    } known[] = {
        {"fooBar", 2, "1,1-1,4 1,1-1,7 "},
        {"foo_Ba", 2, "1,1-1,4 1,1-1,7 "},
        {"foo-Ba", 2, "1,1-1,4 1,1-1,7 "},
        {"AbstractSmartSelect", 4, "1,1-1,9 1,1-1,20 "},
        {"AbstractSmartSelect", 12, "1,9-1,14 1,1-1,20 "},
        {"Abstrac-Smart-elect", 12, "1,9-1,14 1,1-1,20 "},
        {"Abstrac_Smart_elect", 12, "1,9-1,14 1,1-1,20 "},
        {"Abstrac_SmartSelect", 12, "1,9-1,14 1,1-1,20 "},
        {"Hello_World", 4, "1,1-1,6 1,1-1,12 "},
        {"Hello_World", 9, "1,7-1,12 1,1-1,12 "},
        {"Hello_World", 6, "1,1-1,6 1,1-1,12 "},
        {"Hello_World", 7, "1,7-1,12 1,1-1,12 "},
        {"Hello-World", 6, "1,1-1,6 1,1-1,12 "},
        {"Hello-World", 7, "1,7-1,12 1,1-1,12 "},
        {"HelloWorld", 6, "1,6-1,11 1,1-1,11 "},
        // Monaco gives `a0`, without the letter of the cursor: it goes on from the place with the
        // last letter that it saw going back.
        {"a0BC", 3, "1,1-1,5 "},
        {"x_a0BC", 5, "1,3-1,7 1,1-1,7 "},
        {"a0BCd", 3, "1,1-1,6 "},
        {"fooBar", 4, "1,4-1,7 1,1-1,7 "},
    };
    for (uint32_t index = 0; index < sizeof(known) / sizeof(known[0]); index += 1) {
        ranges_are(known[index].text, 1, known[index].column, all, known[index].expected);
    }
}

// Issue 73850: the lines of a range are only there if the next one has them.
static void given_ones(void) {
    bracket_world_open(&self, "type T = {\n\tx: number\n}", 1000);
    const bk_reader reader = bk_document_reader(self.document);
    const bk_moves moves = {.reader = &reader, .tab_size = 4};
    const bk_grow_range given[] = {{9, 10}, {9, 23}, {0, 23}, {11, 12}};
    const bk_grow_place place = {.moves = &moves,
        .spot = {.line = {0}, .column = 9},
        .given = given,
        .given_count = 4,
        .options = all};
    check(&place, "1,10-1,11 1,10-3,2 1,1-3,2 ");
    bracket_world_close(&self);
}

int main(void) {
    static const test_case cases[] = {
        TEST_CASE(the_cases_of_monaco),
        TEST_CASE(with_the_options),
        TEST_CASE(brackets),
        TEST_CASE(parts_of_words),
        TEST_CASE(given_ones),
    };
    return test_run(cases, sizeof(cases) / sizeof(cases[0]));
}

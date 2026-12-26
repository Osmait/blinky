// The line of the cursor. The automatic places are the ones of `suggestModel.test.ts` of Monaco.
#include "base/units.h"
#include "features/completion_place.h"

#include "features/completion_model.h"
#include "features/completion_world.h"
#include "rules/names.h"
#include "test.h"

#include <stdbool.h>
#include <stdint.h>
#include <stdlib.h>
#include <string.h>

static completion_world world;
static uint8_t room[BK_COMPLETION_LINE_BYTES_MAX];

static bk_completion_place place_at(uint32_t line, uint32_t column) {
    completion_world_select(&world, line, column);
    bk_completion_place place = bk_completion_place_read(&world.editor, room);
    TEST_CHECK(place.blanks_bytes == 0);
    bk_completion_place_blanks(&world.editor, &place);
    return place;
}

static bool is_name(bk_name name, const char *wanted) {
    return name.size == strlen(wanted) && memcmp(name.text, wanted, name.size) == 0;
}

// `Context - shouldAutoTrigger`.
static void where_it_opens_on_its_own(void) {
    completion_world_open(&world,
        "Das Pferd frisst keinen Gurkensalat - Philipp Reis 1861.\nWer hat's erfunden?",
        &completion_world_limits);
    TEST_CHECK(place_at(0, 3).is_automatic);
    TEST_CHECK(!place_at(0, 4).is_automatic);
    TEST_CHECK(place_at(0, 1).is_automatic);
    TEST_CHECK(!place_at(0, 2).is_automatic);
    TEST_CHECK(!place_at(0, 55).is_automatic);
    completion_world_close(&world);
}

// `shouldAutoTrigger at embedded language boundaries`.
static void next_to_another_language(void) {
    completion_world_open(&world, "a<xx>a<x>", &completion_world_limits);
    static const bool wanted[] = {false, true, false, true, true, false, true, false, true};
    for (uint32_t at = 0; at < sizeof(wanted); at += 1) {
        TEST_CHECK(place_at(0, at).is_automatic == wanted[at]);
    }
    completion_world_close(&world);
}

static void columns_are_units(void) {
    completion_world_open(
        &world, "\t \xF0\x9F\x98\x80 \xC3\xA9t\xC3\xA9 x", &completion_world_limits);
    // After `ét`: the tab, a blank, two units, a blank and two letters.
    const bk_completion_place place = place_at(0, 10);
    TEST_CHECK(place.column == 7);
    TEST_CHECK(place.line_units == 10);
    TEST_CHECK(place.blanks_bytes == 2);
    TEST_CHECK(place.word_start == 5);
    TEST_CHECK(place.word_end == 8);
    TEST_CHECK(is_name(place.word, "\xC3\xA9t"));
    TEST_CHECK(is_name(place.text, "\t \xF0\x9F\x98\x80 \xC3\xA9t"));
    completion_world_close(&world);
}

static void only_the_blanks_before_the_cursor(void) {
    completion_world_open(&world, "  \t x\n  \n \t", &completion_world_limits);
    const bk_completion_place two = place_at(0, 2);
    const bk_completion_place same = place_at(1, 2);
    const bk_completion_place other = place_at(2, 2);
    TEST_CHECK(two.blanks_bytes == 2 && same.blanks_bytes == 2 && other.blanks_bytes == 2);
    TEST_CHECK(two.blanks_hash == same.blanks_hash);
    TEST_CHECK(two.blanks_hash != other.blanks_hash);
    TEST_CHECK(two.word_start == 2 && two.word_end == 2);
    completion_world_close(&world);
}

// Only the last 4 KiB of the line are read, from a whole letter on.
static void a_long_line(void) {
    enum { LETTERS = 3000 };
    char *text = malloc((size_t)LETTERS * 2U + 4U);
    TEST_CHECK(text != NULL);
    size_t used = 0;
    for (uint32_t at = 0; at < LETTERS; at += 1) {
        text[used++] = '\xC3';
        text[used++] = '\xA9';
    }
    text[used++] = ' ';
    text[used++] = 'x';
    text[used] = '\0';
    completion_world_open(&world, text, &completion_world_limits);
    const bk_completion_place place = place_at(0, LETTERS * 2U + 1U);
    TEST_CHECK(place.column == LETTERS + 1U);
    TEST_CHECK(place.text.size == BK_COMPLETION_LINE_BYTES_MAX - 1U);
    TEST_CHECK((uint8_t)place.text.text[0] == 0xC3);
    TEST_CHECK(place.text.text[place.text.size - 1U] == ' ');
    completion_world_close(&world);
    free(text);
}

static void a_unit_of_the_line(void) {
    completion_world_open(&world, "a\xC3\xA9\n b", &completion_world_limits);
    TEST_CHECK(bk_completion_place_unit(&world.editor, (bk_line){0}, 0) == 'a');
    TEST_CHECK(bk_completion_place_unit(&world.editor, (bk_line){0}, 1) == 0xE9);
    TEST_CHECK(bk_completion_place_unit(&world.editor, (bk_line){0}, 2) == 0);
    TEST_CHECK(bk_completion_place_unit(&world.editor, (bk_line){1}, 0) == ' ');
    completion_world_close(&world);
    // The last bits of these two are the ones of a blank and of a tab.
    completion_world_open(&world, "x\n\u00E9\U00010020\U00020009 ", &completion_world_limits);
    static const uint32_t units[] = {0xE9, 0xD800, 0xDC20, 0xD840, 0xDC09, ' ', 0};
    for (uint32_t at = 0; at < sizeof(units) / sizeof(units[0]); at += 1) {
        TEST_CHECK(bk_completion_place_unit(&world.editor, (bk_line){1}, at) == units[at]);
    }
    completion_world_close(&world);
}

static bool goes_on(const bk_completion_prefix *prefix, uint32_t line, uint32_t column) {
    completion_world_select(&world, line, column);
    return bk_completion_prefix_goes_on(&world.editor, prefix);
}

static void what_a_closed_list_was_after(void) {
    completion_world_open(
        &world, "ab cde\nab cxyz\nab c d\nac cd\n\nab  ", &completion_world_limits);
    completion_world_select(&world, 0, 5);
    const bk_completion_prefix prefix = bk_completion_prefix_read(&world.editor);
    TEST_CHECK(prefix.bytes == 3); // "ab ".
    TEST_CHECK(goes_on(&prefix, 0, 6));
    TEST_CHECK(goes_on(&prefix, 0, 4));
    TEST_CHECK(!goes_on(&prefix, 0, 3)); // Nothing after it.
    TEST_CHECK(!goes_on(&prefix, 0, 2));
    TEST_CHECK(goes_on(&prefix, 1, 7));
    TEST_CHECK(!goes_on(&prefix, 2, 6)); // A blank after it.
    TEST_CHECK(!goes_on(&prefix, 3, 5)); // Another text.
    completion_world_select(&world, 4, 0);
    const bk_completion_prefix none = bk_completion_prefix_read(&world.editor);
    TEST_CHECK(none.bytes == 0);
    completion_world_select(&world, 5, 4);
    // `/\S+\s*$/`: the blanks after the letters go with them.
    TEST_CHECK(bk_completion_prefix_read(&world.editor).bytes == 0);
    completion_world_close(&world);
}

int main(void) {
    static const test_case cases[] = {
        TEST_CASE(where_it_opens_on_its_own),
        TEST_CASE(next_to_another_language),
        TEST_CASE(columns_are_units),
        TEST_CASE(only_the_blanks_before_the_cursor),
        TEST_CASE(a_long_line),
        TEST_CASE(a_unit_of_the_line),
        TEST_CASE(what_a_closed_list_was_after),
    };
    return test_run(cases, sizeof(cases) / sizeof(cases[0]));
}

// A session without what ends it: where the cursors go, and that nothing stays when it goes.
#include "edit/snippet_session.h"

#include "base/result.h"
#include "base/units.h"
#include "edit/cursor.h"
#include "edit/editor.h"
#include "edit/snippet.h"
#include "edit/snippet_insert.h"
#include "edit/snippet_variables.h"
#include "edit/snippet_world.h"
#include "edit/tokens.h"
#include "rules/names.h"
#include "test.h"
#include "text/document.h"
#include "text/reader.h"

#include <stdbool.h>
#include <stddef.h>
#include <stdint.h>
#include <string.h>

static snippet_world world;
static bk_snippet_values values;

static bk_name name_of(const char *text) {
    return (bk_name){.text = (const uint8_t *)text, .size = (uint32_t)strlen(text)};
}

static bk_selection range_of(uint32_t line, uint32_t from, uint32_t to) {
    return (bk_selection){
        .anchor = {.line = {line}, .column = from}, .place = {.line = {line}, .column = to}};
}

static void open(const char *text) {
    snippet_world_open(&world, text);
    bk_editor *editor = &world.editor;
    editor->ask = (bk_tokens_ask){.tokens = &editor->tokens, .document = editor->document};
}

static void start(const char *text) {
    const bk_snippet_insert insert = {.text = name_of(text), .values = &values};
    bool is_in = false;
    TEST_CHECK(bk_snippet_session_start(&world.editor, &insert, &is_in).result == BK_OK);
    TEST_CHECK(is_in);
    bk_editor_settle(&world.editor);
}

static void merge(const char *text) {
    const bk_snippet_insert insert = {.text = name_of(text), .values = &values};
    bool is_in = false;
    TEST_CHECK(bk_snippet_session_merge(&world.editor, &insert, &is_in).result == BK_OK);
    TEST_CHECK(is_in);
    bk_editor_settle(&world.editor);
}

static void move(bool is_forward) {
    TEST_CHECK(bk_snippet_session_move(&world.editor, is_forward).result == BK_OK);
    bk_editor_settle(&world.editor);
}

static void check_text(const char *text) {
    uint8_t found[1024];
    const bk_reader reader = bk_document_reader(world.document);
    const uint64_t bytes = bk_reader_copy(&reader, (bk_byte){0}, found, sizeof(found));
    TEST_CHECK(bytes == strlen(text));
    TEST_CHECK(memcmp(found, text, (size_t)bytes) == 0);
}

static void check_cursors(const bk_selection *expected, uint32_t count) {
    bk_selection found[16];
    TEST_CHECK(bk_editor_selections(&world.editor, found, 16) == count);
    for (uint32_t index = 0; index < count; index += 1) {
        TEST_CHECK(bk_spot_is_same(found[index].anchor, expected[index].anchor));
        TEST_CHECK(bk_spot_is_same(found[index].place, expected[index].place));
    }
}

static void it_goes_to_each_number_and_back(void) {
    open("");
    start("a${2:two}b${1:one}c$0");
    const bk_snippets *self = &world.editor.snippets;
    check_text("atwobonec");
    TEST_CHECK(bk_snippet_session_has_places(self));
    TEST_CHECK(bk_snippet_session_is_first(self));
    const bk_selection first = range_of(0, 5, 8);
    const bk_selection second = range_of(0, 1, 4);
    const bk_selection last = range_of(0, 9, 9);
    check_cursors(&first, 1);
    move(true);
    check_cursors(&second, 1);
    TEST_CHECK(!bk_snippet_session_is_first(self));
    TEST_CHECK(!bk_snippet_session_is_last(self));
    move(true);
    check_cursors(&last, 1);
    TEST_CHECK(bk_snippet_session_is_last(self));
    move(true); // There are no more.
    check_cursors(&last, 1);
    move(false);
    check_cursors(&second, 1);
    bk_snippet_session_end(&world.editor);
    snippet_world_close(&world);
}

static void a_selection_is_in_a_place_or_out(void) {
    open("zz");
    start("a${1:one}b$0");
    TEST_CHECK(bk_snippet_session_is_within(&world.editor));
    const bk_selection inside = range_of(0, 2, 3);
    TEST_CHECK(bk_editor_select(&world.editor, &inside, 1).result == BK_OK);
    TEST_CHECK(bk_snippet_session_is_within(&world.editor));
    const bk_selection outside = range_of(0, 3, 6);
    TEST_CHECK(bk_editor_select(&world.editor, &outside, 1).result == BK_OK);
    TEST_CHECK(!bk_snippet_session_is_within(&world.editor));
    bk_snippet_session_end(&world.editor);
    snippet_world_close(&world);
}

// The places of the one inside come between the ones of the one outside.
static void a_session_inside_of_another(void) {
    open("");
    start("(${1:x})${2:y}$0");
    merge("[${1:a},${2:b}]$0");
    check_text("([a,b])y");
    const bk_selection places[] = {range_of(0, 2, 3), range_of(0, 4, 5), range_of(0, 6, 6),
        range_of(0, 7, 8), range_of(0, 8, 8)};
    for (uint32_t index = 0; index < 5; index += 1) {
        check_cursors(&places[index], 1);
        move(true);
    }
    bk_snippet_session_end(&world.editor);
    snippet_world_close(&world);
}

static void nothing_stays_when_it_ends(void) {
    open("one\ntwo");
    const bk_selection both[] = {range_of(1, 0, 0), range_of(0, 0, 0)};
    TEST_CHECK(bk_editor_select(&world.editor, both, 2).result == BK_OK);
    const uint32_t anchors = world.document->anchors.count_used;
    start("${1:a}$1${2:b}");
    TEST_CHECK(world.document->anchors.count_used > anchors);
    check_text("aabone\naabtwo");
    const bk_selection places[] = {
        range_of(1, 0, 1), range_of(1, 1, 2), range_of(0, 0, 1), range_of(0, 1, 2)};
    check_cursors(places, 4);
    bk_snippet_session_end(&world.editor);
    TEST_CHECK(world.editor.snippets.ones_count == 0);
    TEST_CHECK(world.editor.snippets.stops_count == 0);
    TEST_CHECK(world.editor.snippets.room.text_count == 0);
    // Four cursors have eight anchors, and there were two.
    TEST_CHECK(world.document->anchors.count_used == anchors + 4U);
    snippet_world_close(&world);
}

int main(void) {
    const test_case cases[] = {
        TEST_CASE(it_goes_to_each_number_and_back),
        TEST_CASE(a_selection_is_in_a_place_or_out),
        TEST_CASE(a_session_inside_of_another),
        TEST_CASE(nothing_stays_when_it_ends),
    };
    return test_run(cases, sizeof(cases) / sizeof(cases[0]));
}

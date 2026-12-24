// What a snippet writes at each place, before anything changes. The names are the ones of the tests
// of `snippetSession.test.ts` of Monaco that ask its static functions, which the recorder cannot
// play: they are here by hand.
#include "edit/snippet_insert.h"

#include "base/result.h"
#include "edit/cursor.h"
#include "edit/editor.h"
#include "edit/executor.h"
#include "edit/snippet.h"
#include "edit/snippet_variables.h"
#include "edit/snippet_world.h"
#include "edit/tokens.h"
#include "rules/names.h"
#include "test.h"

#include <stdbool.h>
#include <stddef.h>
#include <stdint.h>
#include <string.h>

static const char text_usual[] = "function foo() {\n    console.log(a);\n}";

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

static void close(void) {
    bk_snippet_room_clear(&world.editor.snippets.room);
    snippet_world_close(&world);
}

static void check_operation(uint32_t index, bk_selection range, const char *text) {
    const bk_executor *executor = &world.editor.executor;
    TEST_CHECK(index < executor->operations_count);
    const bk_operation *operation = &executor->operations[index];
    TEST_CHECK(bk_spot_is_same(operation->first, range.anchor));
    TEST_CHECK(bk_spot_is_same(operation->last, range.place));
    TEST_CHECK(operation->text_bytes == strlen(text));
    TEST_CHECK(memcmp(operation->text, text, operation->text_bytes) == 0);
}

// One template with the cursor at a place, and the text that goes there.
static void check_normalized(uint32_t line, uint32_t column, const char *text, const char *made) {
    open(text_usual);
    const bk_selection place = range_of(line, column, column);
    TEST_CHECK(bk_editor_select(&world.editor, &place, 1).result == BK_OK);
    const bk_snippet_insert insert = {.text = name_of(text), .values = &values};
    TEST_CHECK(bk_snippet_from_cursors(&world.editor, &insert, false) == BK_OK);
    check_operation(0, place, made);
    close();
}

static void normalize_whitespace(void) {
    check_normalized(0, 0, "foo", "foo");
    check_normalized(0, 0, "foo\rbar", "foo\nbar");
    check_normalized(1, 4, "foo\r\tbar", "foo\n        bar");
    check_normalized(1, 2, "foo\r\tbar", "foo\n    bar");
    check_normalized(1, 4, "foo\r\tbar\nfoo", "foo\n        bar\n    foo");
    // The options of a choice stay as they are.
    check_normalized(1, 4, "a\nb${1|foo\\,\nbar|}", "a\n    bfoo,\nbar");
}

// A transform sees the same lines whatever the document has at their ends (#27).
static void a_transform_sees_the_same_lines(void) {
    static const char *const texts[] = {"one\ntwo\nthree", "one\r\ntwo\r\nthree"};
    static const char *const snippets[][2] = {
        {"${TM_SELECTED_TEXT/^(.*)$/<$1>/gm}", "<one>\n<two>\n<three>"},
        {"${TM_SELECTED_TEXT/$/;/gm}", "one;\ntwo;\nthree;"},
        {"${TM_SELECTED_TEXT/\\n/,/gm}", "one,two,three"}};
    for (uint32_t index = 0; index < 6; index += 1) {
        open(texts[index % 2U]);
        world.editor.snippets.room.patterns = &world.editor.room;
        const bk_selection all = {
            .anchor = {.line = {0}, .column = 0}, .place = {.line = {2}, .column = 5}};
        TEST_CHECK(bk_editor_select(&world.editor, &all, 1).result == BK_OK);
        const bk_snippet_insert insert = {
            .text = name_of(snippets[index / 2U][0]), .values = &values};
        TEST_CHECK(bk_snippet_from_cursors(&world.editor, &insert, false) == BK_OK);
        check_operation(0, all, snippets[index / 2U][1]);
        close();
    }
}

static void check_adjusted(uint32_t before, uint32_t after, uint32_t from, uint32_t to) {
    open(text_usual);
    const bk_selection place = range_of(0, 1, 1);
    TEST_CHECK(bk_editor_select(&world.editor, &place, 1).result == BK_OK);
    const bk_snippet_insert insert = {
        .text = name_of("x"), .units_before = before, .units_after = after, .values = &values};
    TEST_CHECK(bk_snippet_from_cursors(&world.editor, &insert, false) == BK_OK);
    check_operation(0, range_of(0, from, to), "x");
    close();
}

static void adjust_selection(void) {
    check_adjusted(1, 0, 0, 1);
    check_adjusted(1111, 0, 0, 1);
    check_adjusted(0, 10, 1, 11);
    check_adjusted(0, 10111, 1, 16);
}

// The ranges and texts of two edits, from the first place to the last.
static void check_edits(const bk_snippet_edit *edits, uint32_t count) {
    const bk_snippet_insert insert = {.edits = edits, .edits_count = count, .values = &values};
    TEST_CHECK(bk_snippet_from_edits(&world.editor, &insert) == BK_OK);
    TEST_CHECK(world.editor.executor.operations_count == count);
}

static void basic(void) {
    open("foo(\"bar\")");
    const bk_snippet_edit edits[] = {
        {.range = range_of(0, 4, 8), .text = name_of("$1")},
        {.range = range_of(0, 0, 0), .text = name_of("const ${1:new_const} = \"bar\"")},
    };
    check_edits(edits, 2);
    check_operation(0, range_of(0, 0, 0), "const new_const = \"bar\"");
    check_operation(1, range_of(0, 4, 8), "new_const");
    TEST_CHECK(world.editor.snippets.ones[0].places == 3); // With the final one, which was added.
    close();
}

static void with_selection_variable(void) {
    open("Some text and a selection");
    const bk_selection selection = range_of(0, 16, 25);
    TEST_CHECK(bk_editor_select(&world.editor, &selection, 1).result == BK_OK);
    const bk_snippet_edit edit = {.range = selection, .text = name_of("wrapped <$SELECTION>")};
    check_edits(&edit, 1);
    check_operation(0, selection, "wrapped <selection>");
    TEST_CHECK(world.editor.snippets.ones[0].places == 0);
    close();
}

static void selected_text_is_of_each_edit(void) {
    open("aaa\nbbb\nccc");
    const bk_selection selection = range_of(0, 0, 3);
    TEST_CHECK(bk_editor_select(&world.editor, &selection, 1).result == BK_OK);
    const bk_snippet_edit edits[] = {
        {.range = range_of(1, 0, 3), .text = name_of("[$TM_SELECTED_TEXT]")},
        {.range = range_of(2, 0, 3), .text = name_of("[$TM_SELECTED_TEXT]")},
    };
    check_edits(edits, 2);
    check_operation(0, range_of(1, 0, 3), "[bbb]");
    check_operation(1, range_of(2, 0, 3), "[ccc]");
    close();
}

static void line_number_is_of_each_edit(void) {
    static char lines[2048];
    uint32_t bytes = 0;
    for (uint32_t line = 0; line < 100; line += 1) {
        memcpy(&lines[bytes], "line\n", 5);
        bytes += 5U;
    }
    lines[bytes - 1U] = '\0';
    open(lines);
    // Values of another length do not move the text of the edits before.
    const bk_snippet_edit edits[] = {
        {.range = range_of(0, 1, 1), .text = name_of("$TM_LINE_NUMBER")},
        {.range = range_of(2, 1, 1), .text = name_of("$TM_LINE_NUMBER")},
        {.range = range_of(99, 1, 1), .text = name_of("$TM_LINE_NUMBER")},
    };
    check_edits(edits, 3);
    check_operation(0, range_of(0, 1, 1), "1");
    check_operation(1, range_of(2, 1, 1), "3");
    check_operation(2, range_of(99, 1, 1), "100");
    close();
}

static void cursor_number_is_the_order_of_the_caller(void) {
    open("xx\nyy");
    const bk_snippet_edit edits[] = {
        {.range = range_of(1, 2, 2), .text = name_of("$CURSOR_NUMBER")},
        {.range = range_of(0, 2, 2), .text = name_of("$CURSOR_NUMBER")},
    };
    check_edits(edits, 2);
    check_operation(0, range_of(0, 2, 2), "2");
    check_operation(1, range_of(1, 2, 2), "1");
    close();
}

// The text that a place takes from a later edit has its variables too.
static void a_place_filled_by_a_later_edit_has_its_variables(void) {
    open("aaa\nbbb");
    const bk_snippet_edit edits[] = {
        {.range = range_of(0, 1, 1), .text = name_of("$1")},
        {.range = range_of(1, 1, 1), .text = name_of("${1:$TM_LINE_NUMBER}")},
    };
    check_edits(edits, 2);
    const bk_snippet_room *room = &world.editor.snippets.room;
    const uint32_t root = world.editor.snippets.ones[0].root;
    for (uint32_t at = bk_marker_next(room, root, root); at != BK_MARKER_NONE;
        at = bk_marker_next(room, root, at)) {
        const bk_marker *marker = &room->markers[at];
        TEST_CHECK(marker->kind != BK_MARKER_VARIABLE || marker->count > 0);
    }
    check_operation(0, range_of(0, 1, 1), "2");
    check_operation(1, range_of(1, 1, 1), "2");
    close();
}

static void edits_that_overlap_are_not_good(void) {
    open("abcd");
    const bk_snippet_edit edits[] = {
        {.range = range_of(0, 0, 3), .text = name_of("x")},
        {.range = range_of(0, 2, 4), .text = name_of("y")},
    };
    const bk_snippet_insert insert = {.edits = edits, .edits_count = 2, .values = &values};
    TEST_CHECK(bk_snippet_from_edits(&world.editor, &insert) == BK_INVALID);
    close();
}

int main(void) {
    const test_case cases[] = {
        TEST_CASE(normalize_whitespace),
        TEST_CASE(a_transform_sees_the_same_lines),
        TEST_CASE(adjust_selection),
        TEST_CASE(basic),
        TEST_CASE(with_selection_variable),
        TEST_CASE(selected_text_is_of_each_edit),
        TEST_CASE(line_number_is_of_each_edit),
        TEST_CASE(cursor_number_is_the_order_of_the_caller),
        TEST_CASE(a_place_filled_by_a_later_edit_has_its_variables),
        TEST_CASE(edits_that_overlap_are_not_good),
    };
    return test_run(cases, sizeof(cases) / sizeof(cases[0]));
}

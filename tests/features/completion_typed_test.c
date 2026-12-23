// What was typed over. `completion_session_replay` compares what a snippet gets of it with Monaco.
#include "features/completion_session.h"
#include "features/completion_typed.h"

#include "edit/cursor.h"
#include "edit/editor.h"
#include "features/completion.h"
#include "features/completion_world.h"
#include "rules/names.h"
#include "test.h"

#include <stdbool.h>
#include <stdint.h>
#include <stdlib.h>
#include <string.h>

static completion_world world;

static void open(const char *text, uint32_t typed_bytes_max) {
    bk_completion_limits limits = completion_world_limits;
    limits.typed_bytes_max = typed_bytes_max;
    completion_world_open(&world, text, &limits);
}

static bk_selection from_to(uint32_t line, uint32_t start, uint32_t line_end, uint32_t end) {
    return (bk_selection){
        .anchor = {.line = {line}, .column = start}, .place = {.line = {line_end}, .column = end}};
}

static void take(const bk_selection *selections, uint32_t count) {
    (void)bk_editor_select(&world.editor, selections, count);
    bk_completion_typed_take(&world.completion.typed, &world.editor);
}

static bool is_typed(uint32_t at, const char *wanted) {
    const bk_completion_typed *typed = &world.completion.typed;
    TEST_CHECK(at < typed->count);
    const bk_name name = typed->names[at];
    return name.size == strlen(wanted) &&
           (name.size == 0 || memcmp(name.text, wanted, name.size) == 0);
}

static void one_for_each_cursor(void) {
    open("one two\nthree", 256);
    const bk_selection some[] = {from_to(0, 0, 0, 3), from_to(0, 5, 0, 5), from_to(1, 5, 0, 6)};
    take(some, 3);
    TEST_CHECK(world.completion.typed.count == 3);
    TEST_CHECK(is_typed(0, "one"));
    TEST_CHECK(is_typed(1, ""));
    TEST_CHECK(is_typed(2, "o\nthree"));
    // Without a selection, what there was goes.
    const bk_selection none = from_to(0, 2, 0, 2);
    take(&none, 1);
    TEST_CHECK(world.completion.typed.count == 0);
    completion_world_close(&world);
}

static void not_while_there_are_proposals(void) {
    open("one two", 256);
    const bk_selection first = from_to(0, 0, 0, 3);
    const bk_selection second = from_to(0, 4, 0, 7);
    take(&first, 1);
    bk_completion_ask(&world.completion);
    take(&second, 1);
    TEST_CHECK(is_typed(0, "one"));
    bk_completion_cancel(&world.completion);
    take(&second, 1);
    TEST_CHECK(is_typed(0, "two"));
    completion_world_close(&world);
}

static void only_the_ones_that_fit(void) {
    open("one two three", 6);
    const bk_selection some[] = {from_to(0, 0, 0, 3), from_to(0, 4, 0, 7), from_to(0, 8, 0, 9)};
    take(some, 3);
    TEST_CHECK(world.completion.typed.count == 2);
    TEST_CHECK(is_typed(1, "two"));
    completion_world_close(&world);
}

// `_maxSelectionLength`.
static void not_a_very_long_one(void) {
    char *text = malloc(BK_COMPLETION_TYPED_UNITS_MAX + 2U);
    TEST_CHECK(text != NULL);
    memset(text, 'a', BK_COMPLETION_TYPED_UNITS_MAX + 1U);
    text[BK_COMPLETION_TYPED_UNITS_MAX + 1U] = '\0';
    open(text, 1U << 17U);
    const bk_selection most = from_to(0, 0, 0, BK_COMPLETION_TYPED_UNITS_MAX);
    const bk_selection more = from_to(0, 0, 0, BK_COMPLETION_TYPED_UNITS_MAX + 1U);
    take(&most, 1);
    TEST_CHECK(world.completion.typed.count == 1);
    take(&more, 1);
    TEST_CHECK(world.completion.typed.count == 0);
    completion_world_close(&world);
    // A line break is two units if the document is written with two.
    text[0] = '\n';
    open(text, 1U << 17U);
    const bk_selection lines = from_to(0, 0, 1, BK_COMPLETION_TYPED_UNITS_MAX - 1U);
    take(&lines, 1);
    TEST_CHECK(world.completion.typed.count == 1);
    world.document->newline_is_pair = true;
    take(&lines, 1);
    TEST_CHECK(world.completion.typed.count == 0);
    completion_world_close(&world);
    free(text);
}

int main(void) {
    static const test_case cases[] = {
        TEST_CASE(one_for_each_cursor),
        TEST_CASE(not_while_there_are_proposals),
        TEST_CASE(only_the_ones_that_fit),
        TEST_CASE(not_a_very_long_one),
    };
    return test_run(cases, sizeof(cases) / sizeof(cases[0]));
}

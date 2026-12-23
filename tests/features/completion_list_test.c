// The order against a slow one is in `completion_model_slow.c`, and against Monaco in
// `completion_replay`.
#include "features/completion_list.h"

#include "base/arena.h"
#include "features/completion_text.h"
#include "rules/names.h"
#include "test.h"

#include <stdalign.h>
#include <stdbool.h>
#include <stddef.h>
#include <stdint.h>
#include <string.h>

#define ITEMS_MAX 6U
#define TEXTS_MAX 64U

static alignas(BK_ARENA_ALIGNMENT_BYTES_MAX) uint8_t memory[2048];
static bk_completion_list list;
static const bk_completion_add here = {
    .source = 1, .line = 3, .place = 5, .word_start = 2, .word_end = 8};

static void open(void) {
    bk_arena arena = bk_arena_open(memory, sizeof(memory));
    list = bk_completion_list_create(&arena, ITEMS_MAX, TEXTS_MAX);
}

static bk_name name(const char *text) {
    return (bk_name){.text = (const uint8_t *)text, .size = (uint32_t)strlen(text)};
}

static bool add(const char *label) {
    const bk_completion_proposal proposal = {
        .label = name(label), .insert = name(label), .id = list.count + list.missing_count};
    return bk_completion_list_add(&list, &here, &proposal);
}

static void the_same_text_is_kept_once(void) {
    open();
    TEST_CHECK(add("foo"));
    TEST_CHECK(list.texts_used == 3);
    TEST_CHECK(add("Foo")); // Its order is by another text, in lower case.
    TEST_CHECK(list.texts_used == 9);
}

static void without_a_range_it_is_the_word(void) {
    open();
    TEST_CHECK(add("foo"));
    TEST_CHECK(list.items[0].place == 5);
    TEST_CHECK(list.items[0].start == 2);
    TEST_CHECK(list.items[0].insert_end == 5);
    TEST_CHECK(list.items[0].replace_end == 8);
}

static void what_is_not_valid_is_not_there(void) {
    open();
    TEST_CHECK(add(""));
    bk_completion_proposal proposal = {.label = name("foo"),
        .has_range = true,
        .range_insert = {.line = 3, .start = 1, .line_end = 3, .end = 5},
        .range_replace = {.line = 3, .start = 1, .line_end = 3, .end = 5}};
    TEST_CHECK(bk_completion_list_add(&list, &here, &proposal));
    TEST_CHECK(list.count == 1);
    proposal.range_replace.start = 2; // They have to start at the same place.
    TEST_CHECK(bk_completion_list_add(&list, &here, &proposal));
    proposal.range_replace = (bk_completion_range){.line = 2, .start = 1, .line_end = 2, .end = 5};
    TEST_CHECK(bk_completion_list_add(&list, &here, &proposal));
    proposal.range_replace = (bk_completion_range){.line = 3, .start = 1, .line_end = 4, .end = 5};
    TEST_CHECK(bk_completion_list_add(&list, &here, &proposal));
    TEST_CHECK(list.count == 1);
    TEST_CHECK(list.invalid_count == 4);
    TEST_CHECK(list.missing_count == 0);
}

static void what_is_left_out(void) {
    open();
    bk_completion_add to = here;
    to.hidden_kinds = 1U << (uint32_t)BK_COMPLETION_KEYWORD;
    bk_completion_proposal proposal = {.label = name("if"), .kind = BK_COMPLETION_KEYWORD};
    TEST_CHECK(bk_completion_list_add(&list, &to, &proposal));
    TEST_CHECK(list.count == 0);
    TEST_CHECK(bk_completion_list_add(&list, &here, &proposal));
    TEST_CHECK(list.count == 1);
    proposal.is_deprecated = true;
    TEST_CHECK(bk_completion_list_add(&list, &here, &proposal));
    TEST_CHECK(list.count == 1);
    to = here;
    to.has_deprecated = true;
    TEST_CHECK(bk_completion_list_add(&list, &to, &proposal));
    TEST_CHECK(list.count == 2);
    TEST_CHECK(list.invalid_count == 0);
}

static void what_does_not_fit_leaves_no_trace(void) {
    char text[TEXTS_MAX + 1U] = {0};
    memset(text, 'a', TEXTS_MAX);
    open();
    TEST_CHECK(add("foo"));
    TEST_CHECK(!add(text));
    TEST_CHECK(list.count == 1);
    TEST_CHECK(list.missing_count == 1);
    TEST_CHECK(list.texts_used == 3);
    // Only the text in lower case has no room.
    memset(text, 'A', TEXTS_MAX);
    text[40] = '\0';
    TEST_CHECK(!add(text));
    TEST_CHECK(list.texts_used == 3);
    TEST_CHECK(list.missing_count == 2);
    for (uint32_t at = 1; at < ITEMS_MAX; at += 1) TEST_CHECK(add("b"));
    TEST_CHECK(!add("c"));
    TEST_CHECK(list.missing_count == 3);
    TEST_CHECK(list.count == ITEMS_MAX);
}

static void what_filters_only_by_case(void) {
    open();
    bk_completion_proposal proposal = {.label = name("Foo"), .filter = name("fOO")};
    TEST_CHECK(bk_completion_list_add(&list, &here, &proposal));
    TEST_CHECK((list.items[0].flags & BK_COMPLETION_IS_ALIKE) != 0);
    proposal.filter = name("");
    TEST_CHECK(bk_completion_list_add(&list, &here, &proposal));
    TEST_CHECK((list.items[1].flags & BK_COMPLETION_IS_ALIKE) == 0);
    TEST_CHECK((list.items[1].flags & BK_COMPLETION_HAS_FILTER) != 0);
    TEST_CHECK(bk_completion_item_filter(&list, 1).size == 0);
}

static void a_bad_source(void) {
    open();
    const bk_completion_add to = {.source = BK_COMPLETION_SOURCES_MAX};
    const bk_completion_proposal proposal = {.label = name("foo")};
    (void)bk_completion_list_add(&list, &to, &proposal);
}

static void a_mistake_stops(void) {
    TEST_CHECK_ASSERTS(a_bad_source, "add->source < BK_COMPLETION_SOURCES_MAX");
}

int main(void) {
    static const test_case cases[] = {
        TEST_CASE(the_same_text_is_kept_once),
        TEST_CASE(without_a_range_it_is_the_word),
        TEST_CASE(what_is_not_valid_is_not_there),
        TEST_CASE(what_is_left_out),
        TEST_CASE(what_does_not_fit_leaves_no_trace),
        TEST_CASE(what_filters_only_by_case),
        TEST_CASE(a_mistake_stops),
    };
    return test_run(cases, sizeof(cases) / sizeof(cases[0]));
}

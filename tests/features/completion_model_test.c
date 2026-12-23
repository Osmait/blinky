// By hand, the small cases that say why. `completion_replay` compares with Monaco.
#include "features/completion_model.h"

#include "base/arena.h"
#include "features/completion_list.h"
#include "features/completion_model_slow.h"
#include "features/completion_text.h"
#include "features/fuzzy_text.h"
#include "rules/names.h"
#include "test.h"

#include <stdalign.h>
#include <stdbool.h>
#include <stddef.h>
#include <stdint.h>
#include <stdio.h>
#include <string.h>

#define ITEMS_MAX 2100U
#define TEXTS_MAX (64U << 10U)
#define ROOM_BYTES (1U << 20U)
#define RUNS 400U
#define BYTES_MAX 1200U

static alignas(BK_ARENA_ALIGNMENT_BYTES_MAX) uint8_t memory[ROOM_BYTES];
static bk_completion_list list;
static bk_completion_model model;

static bk_name name(const char *text) {
    return (bk_name){.text = (const uint8_t *)text, .size = (uint32_t)strlen(text)};
}

static void open(void) {
    bk_arena arena = bk_arena_open(memory, sizeof(memory));
    list = bk_completion_list_create(&arena, ITEMS_MAX, TEXTS_MAX);
    bk_completion_model_create(&model, &arena, &list);
}

static void add(const char *label, const char *filter) {
    const bk_completion_add to = {.source = 0};
    bk_completion_proposal proposal = {.label = name(label), .id = list.count};
    if (filter != NULL) proposal.filter = name(filter);
    TEST_CHECK(bk_completion_list_add(&list, &to, &proposal));
}

static void start(bool is_graceful) {
    const bk_completion_model_options options = {
        .is_graceful = is_graceful, .is_weak_allowed = true};
    bk_completion_model_open(&model, &options, NULL);
}

static void filter(const char *text) {
    const bk_completion_line line = {
        .text = name(text), .column = bk_completion_text_units(name(text))};
    bk_completion_model_filter(&model, &line);
}

static void more_letters_look_at_less(void) {
    open();
    add("foo", NULL);
    add("fob", NULL);
    add("bar", NULL);
    start(false);
    filter("f");
    TEST_CHECK(model.from_count == 3);
    TEST_CHECK(model.shown_count == 2);
    filter("fo");
    TEST_CHECK(model.from_count == 2);
    filter("foo");
    TEST_CHECK(model.shown_count == 1);
    // One letter less looks at all of them again.
    filter("fo");
    TEST_CHECK(model.from_count == 3);
    TEST_CHECK(model.shown_count == 2);
}

static void with_too_many_no_letters_are_swapped(void) {
    char label[16];
    open();
    for (uint32_t at = 0; at < 2000; at += 1) {
        (void)snprintf(label, sizeof(label), "log%u", at);
        add(label, NULL);
    }
    start(true);
    filter("lgo");
    TEST_CHECK(model.shown_count == 2000);
    // One that is not valid counts too, while all of them are looked at.
    const bk_completion_proposal invalid = {.id = 1};
    TEST_CHECK(bk_completion_list_add(&list, &(bk_completion_add){.source = 0}, &invalid));
    start(true);
    filter("lgo");
    TEST_CHECK(model.shown_count == 0);
    list.invalid_count = 0;
    add("log", NULL);
    start(true);
    filter("lgo");
    TEST_CHECK(model.shown_count == 0);
    // Nothing is known of a list that was not opened again, so all of it is looked at.
    filter("log");
    TEST_CHECK(model.shown_count == 2001);
}

static void places_are(const char *text, const uint32_t *expected, uint32_t expected_count) {
    uint32_t places[BK_FUZZY_LETTERS_MAX];
    uint32_t count = 0;
    start(true);
    filter(text);
    TEST_CHECK(model.shown_count == 1);
    bk_completion_model_places(&model, 0, places, &count);
    TEST_CHECK(count == expected_count);
    for (uint32_t at = 0; at < count; at += 1) TEST_CHECK(places[at] == expected[at]);
}

static void where_the_letters_are_seen(void) {
    open();
    add("\u00E9foo", NULL);
    places_are("foo", (const uint32_t[]){2, 3, 4}, 3);
    places_are("\u00E9o", (const uint32_t[]){0, 3}, 2);
    // Two units are one letter.
    open();
    add("\U0001F600ab", NULL);
    places_are("\U0001F600b", (const uint32_t[]){0, 5}, 2);
    // It matched by a text that has nothing to do with the label.
    open();
    add("bar", "foo");
    places_are("foo", NULL, 0);
    open();
    add("a.foo", "foo");
    places_are("foo", (const uint32_t[]){2, 3, 4}, 3);
    // And by one that only changes the case.
    open();
    add("FOO", "foo");
    places_are("foo", (const uint32_t[]){0, 1, 2}, 3);
}

static void a_word_longer_than_the_line_that_is_kept(void) {
    static uint8_t text[BK_COMPLETION_LINE_BYTES_MAX];
    memset(text, 'a', sizeof(text));
    open();
    add("a", NULL);
    start(true);
    const bk_completion_line line = {
        .text = {.text = text, .size = sizeof(text)}, .column = sizeof(text) + 10U};
    bk_completion_model_filter(&model, &line);
    TEST_CHECK(model.shown_count == 0);
}

static void as_the_slow_one(void) {
    static uint8_t bytes[BYTES_MAX];
    test_random random = {.state = 11};
    for (uint32_t run = 0; run < RUNS; run += 1) {
        const uint32_t count = test_random_next(&random) % BYTES_MAX;
        for (uint32_t at = 0; at < count; at += 1) bytes[at] = (uint8_t)test_random_next(&random);
        completion_model_slow_run(bytes, count);
    }
}

int main(void) {
    static const test_case cases[] = {
        TEST_CASE(more_letters_look_at_less),
        TEST_CASE(with_too_many_no_letters_are_swapped),
        TEST_CASE(where_the_letters_are_seen),
        TEST_CASE(a_word_longer_than_the_line_that_is_kept),
        TEST_CASE(as_the_slow_one),
    };
    return test_run(cases, sizeof(cases) / sizeof(cases[0]));
}

// The limits. What is selected is compared with Monaco in `completion_replay`.
#include "features/completion_picks.h"

#include "base/arena.h"
#include "features/completion_list.h"
#include "features/completion_model.h"
#include "rules/grammar.h"
#include "rules/names.h"
#include "test.h"

#include <stdalign.h>
#include <stdbool.h>
#include <stddef.h>
#include <stdint.h>
#include <stdio.h>
#include <string.h>

#define PICKS_MAX 10U
#define TEXTS_MAX 60U
#define ITEMS_MAX 64U

static alignas(BK_ARENA_ALIGNMENT_BYTES_MAX) uint8_t memory[1U << 17U];
static bk_completion_picks picks;
static bk_completion_list list;
static bk_completion_model model;
static bk_completion_pick_place place;

static bk_name name(const char *text) {
    return (bk_name){.text = (const uint8_t *)text, .size = (uint32_t)strlen(text)};
}

static void open(bk_completion_selection selection) {
    bk_arena arena = bk_arena_open(memory, sizeof(memory));
    picks = bk_completion_picks_create(&arena, PICKS_MAX, TEXTS_MAX);
    list = bk_completion_list_create(&arena, ITEMS_MAX, 1U << 12U);
    bk_completion_model_create(&model, &arena, &list);
    bk_completion_picks_open(&picks, selection);
    place = (bk_completion_pick_place){.language = name("c")};
}

static uint32_t add(const char *label, const char *insert) {
    const bk_completion_add to = {.source = 0};
    const bk_completion_proposal proposal = {.label = name(label), .insert = name(insert)};
    TEST_CHECK(bk_completion_list_add(&list, &to, &proposal));
    return list.count - 1U;
}

static void show(void) {
    const bk_completion_model_options options = {.is_weak_allowed = true};
    const bk_completion_line line = {.text = name("")};
    bk_completion_model_open(&model, &options, NULL);
    bk_completion_model_filter(&model, &line);
}

static void accept(uint32_t item) {
    bk_completion_picks_add(&picks, &place, &list, item);
}

static void is_kept(uint32_t at, const char *key, const char *insert) {
    const bk_completion_pick pick = bk_completion_picks_at(&picks, at);
    TEST_CHECK(pick.key.size == strlen(key));
    TEST_CHECK(memcmp(pick.key.text, key, pick.key.size) == 0);
    TEST_CHECK(pick.insert.size == strlen(insert));
    TEST_CHECK(memcmp(pick.insert.text, insert, pick.insert.size) == 0);
}

static void the_oldest_ones_go(void) {
    char label[2] = "a";
    open(BK_COMPLETION_SELECT_RECENT);
    for (uint32_t at = 0; at < PICKS_MAX; at += 1) {
        label[0] = (char)('a' + at);
        accept(add(label, label));
    }
    TEST_CHECK(picks.count == PICKS_MAX);
    accept(0); // The one that was there is the last one now.
    TEST_CHECK(picks.count == PICKS_MAX);
    is_kept(0, "c/b", "b");
    is_kept(PICKS_MAX - 1U, "c/a", "a");
    // One more, and only 66 of each 100 stay.
    accept(add("z", "z"));
    TEST_CHECK(picks.count == 7);
    is_kept(0, "c/f", "f");
    is_kept(6, "c/z", "z");
}

static void as_many_as_the_bytes_allow(void) {
    open(BK_COMPLETION_SELECT_RECENT);
    const uint32_t first = add("first", "0123456789"); // 17 bytes.
    const uint32_t second = add("second", "0123456789");
    const uint32_t third = add("third", "0123456789");
    accept(first);
    accept(second);
    accept(third);
    TEST_CHECK(picks.count == 3);
    TEST_CHECK(picks.texts_used == 52);
    accept(add("fourth", "0123456789"));
    TEST_CHECK(picks.count == 3);
    is_kept(0, "c/second", "0123456789");
    show();
    TEST_CHECK(bk_completion_picks_select(&picks, &place, &model) == 3);
    // This one fits nowhere, and the others stay.
    accept(add("fifth", "0123456789012345678901234567890123456789012345678901234567890123"));
    TEST_CHECK(picks.count == 3);
    TEST_CHECK(picks.texts_used <= TEXTS_MAX);
    // And it takes the place of the one with its name.
    accept(add("second", "0123456789012345678901234567890123456789012345678901234567890123"));
    TEST_CHECK(picks.count == 2);
    is_kept(0, "c/third", "0123456789");
}

// As many as an app may ask for come back at once, and all of them are found.
static void many_come_back(void) {
    enum { MANY = 65535, BYTES = 12 };
    static alignas(BK_ARENA_ALIGNMENT_BYTES_MAX) uint8_t many[1U << 22U];
    bk_arena arena = bk_arena_open(many, sizeof(many));
    bk_completion_picks all = bk_completion_picks_create(&arena, MANY, MANY * BYTES);
    bk_completion_picks_open(&all, BK_COMPLETION_SELECT_RECENT);
    for (uint32_t turn = 0; turn < 2; turn += 1) {
        // The second time, the last one is there already.
        for (uint32_t at = turn == 0 ? 0 : MANY - 1U; at < MANY; at += 1) {
            char key[8];
            (void)snprintf(key, sizeof(key), "c/%05u", at);
            const bk_completion_pick pick = {.key = name(key), .insert = name("abc")};
            bk_completion_picks_restore(&all, &pick);
        }
        TEST_CHECK(all.count == MANY);
    }
    const bk_completion_pick last = bk_completion_picks_at(&all, MANY - 1U);
    TEST_CHECK(memcmp(last.key.text, "c/65534", 7) == 0);
}

static void what_is_saved_may_say_anything(void) {
    open(BK_COMPLETION_SELECT_RECENT);
    bk_completion_pick pick = {.key = name("c/foo"), .insert = name("foo")};
    pick.kind = BK_COMPLETION_KINDS;
    bk_completion_picks_restore(&picks, &pick);
    pick = (bk_completion_pick){.key = name("no language"), .insert = name("foo")};
    bk_completion_picks_restore(&picks, &pick);
    pick = (bk_completion_pick){.key = name("")};
    bk_completion_picks_restore(&picks, &pick);
    TEST_CHECK(picks.count == 0);
    pick = (bk_completion_pick){.key = name("c/"), .insert = name("")};
    bk_completion_picks_restore(&picks, &pick);
    TEST_CHECK(picks.count == 1);
    is_kept(0, "c/", "");
}

// One that fits nowhere does not make another one the last that was accepted (#341).
static void one_too_large_touches_no_other(void) {
    open(BK_COMPLETION_SELECT_RECENT);
    (void)add("first", "1");
    (void)add("second", "2");
    const bk_completion_pick kept[] = {{.key = name("c/first"), .insert = name("1")},
        {.key = name("c/second"), .insert = name("2")}};
    bk_completion_picks_restore(&picks, &kept[0]);
    bk_completion_picks_restore(&picks, &kept[1]);
    accept(add("third", "0123456789012345678901234567890123456789012345678901234567890123"));
    TEST_CHECK(picks.count == 2);
    show();
    // Both are as old, so it is the first one that is seen.
    TEST_CHECK(bk_completion_picks_select(&picks, &place, &model) == 0);
    accept(1);
    TEST_CHECK(bk_completion_picks_select(&picks, &place, &model) == 1);
}

static void the_last_one_of_the_same_score(void) {
    open(BK_COMPLETION_SELECT_RECENT);
    (void)add("a", "a");
    const uint32_t second = add("b", "b");
    const uint32_t third = add("c", "c");
    show();
    TEST_CHECK(bk_completion_picks_select(&picks, &place, &model) == 0);
    accept(third);
    accept(second);
    TEST_CHECK(bk_completion_picks_select(&picks, &place, &model) == 1);
    accept(third);
    TEST_CHECK(bk_completion_picks_select(&picks, &place, &model) == 2);
    // After a blank nothing is remembered, and in another language either.
    place.is_after_blank = true;
    TEST_CHECK(bk_completion_picks_select(&picks, &place, &model) == 0);
    place = (bk_completion_pick_place){.language = name("d")};
    TEST_CHECK(bk_completion_picks_select(&picks, &place, &model) == 0);
    // The ones that were saved are as old as each other, and the first one that is seen wins.
    open(BK_COMPLETION_SELECT_RECENT);
    (void)add("a", "a");
    (void)add("b", "b");
    (void)add("c", "c");
    show();
    const bk_completion_pick saved[] = {
        {.key = name("c/c"), .insert = name("c")}, {.key = name("c/b"), .insert = name("b")}};
    bk_completion_picks_restore(&picks, &saved[0]);
    bk_completion_picks_restore(&picks, &saved[1]);
    TEST_CHECK(bk_completion_picks_select(&picks, &place, &model) == 1);
    // The one that is found with the same label inserts another thing.
    open(BK_COMPLETION_SELECT_RECENT);
    accept(add("b", "b"));
    list.count = 0;
    (void)add("a", "a");
    (void)add("b", "other");
    show();
    TEST_CHECK(bk_completion_picks_select(&picks, &place, &model) == 0);
}

static void which_letter_is_looked_at(void) {
    // From the tenth letter on, it is the first one that Monaco wanted, or a later one.
    TEST_CHECK(bk_completion_picks_unit(0, 5) == BK_INDEX_NONE);
    TEST_CHECK(bk_completion_picks_unit(9, 9) == 8);
    TEST_CHECK(bk_completion_picks_unit(9, 20) == 8);
    TEST_CHECK(bk_completion_picks_unit(12, 12) == 11);
    TEST_CHECK(bk_completion_picks_unit(12, 40) == 14);
    TEST_CHECK(bk_completion_picks_unit(3, 40) == 36);
    TEST_CHECK(bk_completion_picks_unit(3, 4) == 2);
}

int main(void) {
    static const test_case cases[] = {
        TEST_CASE(the_oldest_ones_go),
        TEST_CASE(as_many_as_the_bytes_allow),
        TEST_CASE(one_too_large_touches_no_other),
        TEST_CASE(many_come_back),
        TEST_CASE(what_is_saved_may_say_anything),
        TEST_CASE(the_last_one_of_the_same_score),
        TEST_CASE(which_letter_is_looked_at),
    };
    return test_run(cases, sizeof(cases) / sizeof(cases[0]));
}

#include "rules/pattern_set.h"

#include "base/arena.h"
#include "base/fold.h"
#include "rules/pattern.h"
#include "test.h"

#include <stdalign.h>
#include <stdbool.h>
#include <stdint.h>
#include <string.h>

#define RANGES_MAX 4000U
#define POINTS 2000U // Of the simple version. All the letters of Latin and Greek are there.

static alignas(BK_ARENA_ALIGNMENT_BYTES_MAX) uint8_t memory[(2U * RANGES_MAX * 8U) + 128U];
static bool expected[POINTS];

static void drafts_open(bk_set_draft *one, bk_set_draft *other) {
    bk_arena arena = bk_arena_open(memory, sizeof(memory));
    *one = bk_set_draft_create(&arena, RANGES_MAX);
    *other = bk_set_draft_create(&arena, RANGES_MAX);
}

static bool draft_has(const bk_set_draft *draft, uint32_t letter) {
    for (uint32_t index = 0; index < draft->count; index += 1) {
        if (draft->ranges[index].first <= letter && letter <= draft->ranges[index].last)
            return true;
    }
    return false;
}

static void draft_check(bk_set_draft *draft) {
    bk_set_draft_sort(draft);
    TEST_CHECK(!draft->is_full);
    for (uint32_t index = 1; index < draft->count; index += 1) {
        // In order, and with something in between.
        TEST_CHECK(draft->ranges[index - 1U].last + 1U < draft->ranges[index].first);
    }
    for (uint32_t letter = 0; letter < POINTS; letter += 1) {
        TEST_CHECK(draft_has(draft, letter) == expected[letter]);
    }
}

static void ranges_in_any_order_are_a_set(void) {
    test_random random = {.state = 2};
    for (uint32_t round = 0; round < 300; round += 1) {
        bk_set_draft draft;
        bk_set_draft other;
        drafts_open(&draft, &other);
        (void)memset(expected, 0, sizeof(expected));
        for (uint32_t count = test_random_next(&random) % 30U; count > 0; count -= 1) {
            const uint32_t first = test_random_next(&random) % (POINTS - 60U);
            const uint32_t last = first + (test_random_next(&random) % 60U);
            bk_set_draft_add(&other, first, last);
            for (uint32_t letter = first; letter <= last; letter += 1) expected[letter] = true;
        }
        const bool is_negated = round % 2U == 0;
        bk_set_draft_join(&draft, &other, is_negated);
        for (uint32_t letter = 0; letter < POINTS && is_negated; letter += 1) {
            expected[letter] = !expected[letter];
        }
        draft_check(&draft);
        TEST_CHECK(draft_has(&draft, BK_PATTERN_POINT_MAX) == is_negated);
    }
}

static void the_other_cases_come_too(void) {
    test_random random = {.state = 3};
    for (uint32_t round = 0; round < 200; round += 1) {
        bk_set_draft draft;
        bk_set_draft other;
        drafts_open(&draft, &other);
        const uint32_t first = test_random_next(&random) % (POINTS - 100U);
        const uint32_t last = first + (test_random_next(&random) % 100U);
        bk_set_draft_add(&draft, first, last);
        bk_set_draft_add_cases(&draft, true);
        (void)memset(expected, 0, sizeof(expected));
        for (uint32_t letter = 0; letter < POINTS; letter += 1) {
            for (uint32_t same = first; same <= last; same += 1) {
                if (bk_fold(same) == bk_fold(letter)) expected[letter] = true;
            }
        }
        draft_check(&draft);
    }
}

static void names_are_found(void) {
    bk_set_draft draft;
    bk_set_draft other;
    drafts_open(&draft, &other);
    TEST_CHECK(bk_set_draft_add_property(&draft, (const uint8_t *)"Lu", 2));
    TEST_CHECK(draft_has(&draft, 'A'));
    TEST_CHECK(!draft_has(&draft, 'a'));
    TEST_CHECK(draft_has(&draft, 0xD1));
    TEST_CHECK(!bk_set_draft_add_property(&draft, (const uint8_t *)"Lux", 3));
    TEST_CHECK(!bk_set_draft_add_property(&draft, (const uint8_t *)"Number", 5));
    TEST_CHECK(bk_set_draft_add_property(&draft, (const uint8_t *)"Number", 6));
    TEST_CHECK(draft_has(&draft, '7'));
}

static void what_does_not_fit_is_said(void) {
    bk_set_draft draft;
    bk_set_draft other;
    drafts_open(&draft, &other);
    for (uint32_t index = 0; index <= RANGES_MAX; index += 1) {
        TEST_CHECK(!draft.is_full);
        bk_set_draft_add(&draft, index * 2U, index * 2U);
    }
    TEST_CHECK(draft.is_full);
    bk_set_draft_join(&other, &draft, false);
    TEST_CHECK(other.is_full);
    bk_set_draft_clear(&draft);
    TEST_CHECK(!draft.is_full);
}

static void add_a_range_the_wrong_way_around(void) {
    bk_set_draft draft;
    bk_set_draft other;
    drafts_open(&draft, &other);
    bk_set_draft_add(&draft, 2, 1);
}

static void misuse_stops_the_program(void) {
    TEST_CHECK_ASSERTS(add_a_range_the_wrong_way_around, "first <= last");
}

int main(void) {
    static const test_case cases[] = {
        TEST_CASE(ranges_in_any_order_are_a_set),
        TEST_CASE(the_other_cases_come_too),
        TEST_CASE(names_are_found),
        TEST_CASE(what_does_not_fit_is_said),
        TEST_CASE(misuse_stops_the_program),
    };
    return test_run(cases, sizeof(cases) / sizeof(cases[0]));
}

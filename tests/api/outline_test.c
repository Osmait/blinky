// Symbols and problems, as an app sees them: only with `blinky.h`.
#define BLK_UNSTABLE
#include "blinky.h"

#include "test.h"

#include <stdbool.h>
#include <stddef.h>
#include <stdint.h>

static void what_an_app_does(void) {
    blk_symbol symbols[] = {{.start = 0, .end = 40}, {.start = 10, .end = 20, .depth = 1}};
    uint32_t found = 0;
    TEST_CHECK(blk_symbols_at(symbols, 2, 15, &found) == BLK_OK);
    TEST_CHECK(found == 1);
    TEST_CHECK(blk_symbols_at(symbols, 2, 50, &found) == BLK_OK);
    TEST_CHECK(found == UINT32_MAX);
    blk_outline_mark marks[] = {
        {.start = 1, .end = 3, .severity = 1}, {.start = 12, .end = 14, .severity = 2}};
    TEST_CHECK(blk_symbols_mark(symbols, 2, marks, 2) == BLK_OK);
    TEST_CHECK(symbols[0].marks == 1);
    TEST_CHECK(symbols[0].severity == 2);
    TEST_CHECK(symbols[1].marks == 1);
    TEST_CHECK(marks[1].symbol == 1);
    blk_problem problems[] = {{.start = 12, .end = 14, .id = 7}, {.start = 1, .end = 3, .id = 9}};
    TEST_CHECK(blk_problems_sort(problems, 2, BLK_PROBLEMS_BY_PLACE) == BLK_OK);
    TEST_CHECK(problems[0].id == 9);
    blk_problems_question question = {.place = 5, .current = UINT32_MAX, .is_next = 1};
    TEST_CHECK(blk_problems_next(problems, 2, &question, &found) == BLK_OK);
    TEST_CHECK(found == 1);
    TEST_CHECK(blk_problems_next(NULL, 0, &question, &found) == BLK_NOTHING_TO_DO);
}

static void what_is_refused(void) {
    blk_symbol symbols[] = {{.start = 0, .end = 40, .depth = 1}};
    blk_outline_mark marks[] = {{.start = 3, .end = 4}, {.start = 1, .end = 2}};
    uint32_t found = 0;
    TEST_CHECK(blk_symbols_at(symbols, 1, 0, &found) == BLK_INVALID);
    TEST_CHECK(blk_symbols_at(NULL, 1, 0, &found) == BLK_INVALID);
    TEST_CHECK(blk_symbols_mark(symbols, 1, marks, 1) == BLK_INVALID);
    TEST_CHECK(blk_symbols_mark(symbols, 0, marks, 2) == BLK_INVALID);
    TEST_CHECK(blk_symbols_mark(symbols, 0, NULL, 1) == BLK_INVALID);
    blk_problem problems[] = {{.start = 3, .end = 2}};
    TEST_CHECK(blk_problems_sort(problems, 1, BLK_PROBLEMS_BY_PLACE) == BLK_INVALID);
    TEST_CHECK(blk_problems_sort(problems, 0, 2) == BLK_UNSUPPORTED);
    const blk_problems_question question = {.is_next = 2};
    TEST_CHECK(blk_problems_next(problems, 0, &question, &found) == BLK_NOTHING_TO_DO);
}

// From the one that is shown, only that one and the next are read, and without it all of them.
static void what_a_step_reads(void) {
    blk_problem problems[4] = {{.start = 1, .end = 2}, {.start = 3, .end = 4},
        {.start = 5, .end = 6}, {.start = 9, .end = 8}};
    for (uint32_t current = 0; current < 4; current += 1) {
        for (uint32_t is_next = 0; is_next < 2; is_next += 1) {
            const blk_problems_question question = {.current = current, .is_next = is_next};
            const uint32_t wanted = (current + (is_next != 0 ? 1U : 3U)) % 4U;
            const bool is_good = current != 3 && wanted != 3;
            uint32_t found = 9;
            const blk_result result = blk_problems_next(problems, 4, &question, &found);
            TEST_CHECK(result == (is_good ? BLK_OK : BLK_INVALID));
            TEST_CHECK(found == (is_good ? wanted : 9U));
        }
    }
    const blk_problems_question nearest = {.place = 1, .current = UINT32_MAX};
    uint32_t found = 0;
    TEST_CHECK(blk_problems_next(problems, 4, &nearest, &found) == BLK_INVALID);
    TEST_CHECK(blk_problems_next(NULL, 4, &nearest, &found) == BLK_INVALID);
    const blk_problems_question first = {.current = 0};
    TEST_CHECK(blk_problems_next(NULL, 4, &first, &found) == BLK_INVALID);
    TEST_CHECK(blk_problems_next(problems, 1, &first, &found) == BLK_OK && found == 0);
}

int main(void) {
    static const test_case cases[] = {
        TEST_CASE(what_an_app_does),
        TEST_CASE(what_is_refused),
        TEST_CASE(what_a_step_reads),
    };
    return test_run(cases, sizeof(cases) / sizeof(cases[0]));
}

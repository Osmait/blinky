#include "features/problems.h"

#include "blinky.h"

#include "test.h"

#include <stdbool.h>
#include <stddef.h>
#include <stdint.h>

static blk_problem problem(uint32_t file, uint64_t start, uint64_t end, uint32_t severity) {
    return (blk_problem){.file = file, .start = start, .end = end, .severity = severity};
}

static void order_is(const blk_problem *problems, const uint32_t *ids, uint32_t count) {
    for (uint32_t index = 0; index < count; index += 1) {
        TEST_CHECK(problems[index].id == ids[index]);
    }
}

static void in_order(void) {
    blk_problem problems[] = {problem(1, 0, 1, 8), problem(0, 5, 9, 4), problem(0, 5, 6, 2),
        problem(0, 7, 8, 8), problem(0, 5, 6, 8), problem(0, 5, 6, 8)};
    for (uint32_t index = 0; index < 6; index += 1) problems[index].id = index;
    bk_problems_sort(problems, 6, false);
    order_is(problems, (const uint32_t[]){4, 5, 2, 1, 3, 0}, 6);
    bk_problems_sort(problems, 6, true);
    order_is(problems, (const uint32_t[]){4, 5, 3, 1, 2, 0}, 6);
    bk_problems_sort(NULL, 0, true);
}

static uint32_t from(
    const blk_problem *problems, uint32_t count, uint32_t file, uint64_t place, bool is_next) {
    const blk_problems_question question = {
        .file = file, .place = place, .current = UINT32_MAX, .is_next = is_next ? 1U : 0U};
    return bk_problems_next(problems, count, &question);
}

static void from_the_cursor(void) {
    const blk_problem problems[] = {problem(0, 2, 4, 8), problem(0, 8, 9, 8), problem(0, 9, 12, 8)};
    TEST_CHECK(from(problems, 3, 0, 0, true) == 0);
    TEST_CHECK(from(problems, 3, 0, 0, false) == 2);
    TEST_CHECK(from(problems, 3, 0, 3, true) == 0);
    TEST_CHECK(from(problems, 3, 0, 3, false) == 0);
    TEST_CHECK(from(problems, 3, 0, 6, true) == 1);
    TEST_CHECK(from(problems, 3, 0, 6, false) == 0);
    TEST_CHECK(from(problems, 3, 0, 9, true) == 1);
    TEST_CHECK(from(problems, 3, 0, 20, true) == 0);
    TEST_CHECK(from(problems, 3, 0, 20, false) == 2);
    TEST_CHECK(from(NULL, 0, 0, 0, true) == UINT32_MAX);
}

// Monaco takes the first one of the list, so a worse one after the cursor goes before the one that
// is under it (#623).
static void under_the_cursor(void) {
    static const struct {
        bool is_by_severity;
        bool is_next;
        uint64_t start;
    } cases[] = {{false, true, 10}, {false, false, 10}, {true, true, 90}, {true, false, 10}};
    for (uint32_t index = 0; index < 4; index += 1) {
        blk_problem problems[] = {
            problem(0, 10, 12, 2), problem(0, 90, 92, 8), problem(0, 60, 62, 4)};
        bk_problems_sort(problems, 3, cases[index].is_by_severity);
        const uint32_t at = from(problems, 3, 0, 11, cases[index].is_next);
        TEST_CHECK(at < 3 && problems[at].start == cases[index].start);
    }
}

static void several_files(void) {
    const blk_problem problems[] = {problem(1, 2, 4, 8), problem(1, 8, 9, 8), problem(3, 0, 1, 8)};
    TEST_CHECK(from(problems, 3, 0, 5, true) == 0);
    TEST_CHECK(from(problems, 3, 0, 5, false) == 2);
    TEST_CHECK(from(problems, 3, 2, 5, true) == 2);
    TEST_CHECK(from(problems, 3, 2, 5, false) == 1);
    TEST_CHECK(from(problems, 3, 4, 5, true) == 0);
    TEST_CHECK(from(problems, 3, 4, 5, false) == 2);
    // After the last one of a file comes the next file.
    TEST_CHECK(from(problems, 3, 1, 20, true) == 2);
    TEST_CHECK(from(problems, 3, 1, 20, false) == 1);
    TEST_CHECK(from(problems, 3, 3, 0, false) == 2);
}

static void from_the_one_that_is_shown(void) {
    const blk_problem problems[] = {problem(0, 2, 4, 8), problem(0, 8, 9, 8), problem(1, 0, 1, 8)};
    for (uint32_t current = 0; current < 3; current += 1) {
        const blk_problems_question next = {.place = 90, .current = current, .is_next = 1};
        const blk_problems_question before = {.place = 90, .current = current, .is_next = 0};
        TEST_CHECK(bk_problems_next(problems, 3, &next) == (current + 1U) % 3U);
        TEST_CHECK(bk_problems_next(problems, 3, &before) == (current + 2U) % 3U);
    }
}

int main(void) {
    static const test_case cases[] = {
        TEST_CASE(in_order),
        TEST_CASE(from_the_cursor),
        TEST_CASE(under_the_cursor),
        TEST_CASE(several_files),
        TEST_CASE(from_the_one_that_is_shown),
    };
    return test_run(cases, sizeof(cases) / sizeof(cases[0]));
}

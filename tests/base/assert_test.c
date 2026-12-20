#include "base/assert.h"

#include "test.h"

#include <stddef.h>
#include <stdint.h>

static volatile uint32_t one = 1; // The compiler cannot know that it is always 1.

static void one_equals_two(void) {
    BLK_ASSERT(one == 2);
}

static void a_false_fact_stops_the_program(void) {
    TEST_CHECK_ASSERTS(one_equals_two, "one == 2");
}

static void a_true_fact_does_nothing(void) {
    BLK_ASSERT(one == 1);
    blk_assert_handler_set(NULL, NULL);
    BLK_ASSERT(one != 2);
}

int main(void) {
    static const test_case cases[] = {
        TEST_CASE(a_false_fact_stops_the_program),
        TEST_CASE(a_true_fact_does_nothing),
    };
    return test_run(cases, sizeof(cases) / sizeof(cases[0]));
}

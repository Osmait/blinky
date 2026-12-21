#include "api/convert.h"

#include "blinky.h"

#include "base/result.h"
#include "base/tree_nodes.h"
#include "test.h"

#include <stddef.h>

static void the_four_sums_are_in_their_place(void) {
    const bk_tree_sums sums = {.of = {40, 10, 20, 30}};
    const blk_place place = bk_api_place(&sums);
    TEST_CHECK(place.byte == 40);
    TEST_CHECK(place.line == 10);
    TEST_CHECK(place.point == 20);
    TEST_CHECK(place.unit == 30);
    TEST_CHECK(bk_api_result(BK_BUSY) == BLK_BUSY);
    TEST_CHECK(bk_api_result(BK_NEEDS_TOKENS) == BLK_NEEDS_TOKENS);
}

static void use_no_document(void) {
    (void)bk_api_document(NULL);
}

static void use_no_text(void) {
    (void)bk_api_reader(NULL);
}

static void misuse_stops_the_program(void) {
    TEST_CHECK_ASSERTS(use_no_document, "document != NULL");
    TEST_CHECK_ASSERTS(use_no_text, "text != NULL");
}

int main(void) {
    static const test_case cases[] = {
        TEST_CASE(the_four_sums_are_in_their_place),
        TEST_CASE(misuse_stops_the_program),
    };
    return test_run(cases, sizeof(cases) / sizeof(cases[0]));
}

// The version that is running, and the name of each result.
#include "blinky.h"

#include "test.h"

#include <stdint.h>
#include <string.h>

typedef struct named {
    blk_result result;
    const char *name;
} named;

#define NAMED(result) {result, #result}

static const named results[] = {
    NAMED(BLK_OK),
    NAMED(BLK_LIMIT_REACHED),
    NAMED(BLK_INVALID),
    NAMED(BLK_SNAPSHOT_HOLDS_MEMORY),
    NAMED(BLK_NOTHING_TO_DO),
    NAMED(BLK_OUT_OF_MEMORY),
    NAMED(BLK_BUSY),
    NAMED(BLK_NEEDS_TOKENS),
    NAMED(BLK_UNSUPPORTED),
    NAMED(BLK_NEEDS_WIDTHS),
};

static void the_library_is_the_one_of_its_header(void) {
    const uint32_t version = blk_version();
    TEST_CHECK(version == BLK_VERSION);
    TEST_CHECK(version / 1000000U == BLK_VERSION_MAJOR);
    TEST_CHECK(version / 1000U % 1000U == BLK_VERSION_MINOR);
    TEST_CHECK(version % 1000U == BLK_VERSION_PATCH);
}

static void each_result_has_the_name_of_the_header(void) {
    const uint32_t count = sizeof(results) / sizeof(results[0]);
    for (uint32_t at = 0; at < count; at += 1) {
        TEST_CHECK(results[at].result == -(blk_result)at);
        TEST_CHECK(strcmp(blk_result_name(results[at].result), results[at].name) == 0);
    }
    // One that is new goes to the list above. What is not a result has something to write too.
    const blk_result others[] = {1, -(blk_result)count, INT32_MIN, INT32_MAX};
    for (uint32_t at = 0; at < sizeof(others) / sizeof(others[0]); at += 1) {
        TEST_CHECK(strcmp(blk_result_name(others[at]), "unknown") == 0);
    }
}

int main(void) {
    static const test_case cases[] = {TEST_CASE(the_library_is_the_one_of_its_header),
        TEST_CASE(each_result_has_the_name_of_the_header)};
    return test_run(cases, sizeof(cases) / sizeof(cases[0]));
}

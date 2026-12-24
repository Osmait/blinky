#include "api/pieces.h"

#include "rules/names.h"
#include "test.h"

#include <stddef.h>
#include <stdint.h>

static const uint8_t letters[] = "a\xC3\xA9";

static void whole_letters_are_good(void) {
    const blk_piece whole = {.text = letters, .text_bytes = 3};
    TEST_CHECK(bk_api_piece_is_good(&whole));
    const bk_name name = bk_api_piece_name(&whole);
    TEST_CHECK(name.text == letters);
    TEST_CHECK(name.size == 3);
    TEST_CHECK(bk_api_piece_is_good(&(blk_piece){.text = NULL}));
    TEST_CHECK(!bk_api_piece_is_good(&(blk_piece){.text = letters, .text_bytes = 2}));
    TEST_CHECK(!bk_api_piece_is_good(&(blk_piece){.text = NULL, .text_bytes = 1}));
}

// The length is looked at before the text.
static void a_piece_of_more_than_two_gigabytes_is_not_good(void) {
    const uint64_t most = INT32_MAX;
    TEST_CHECK(!bk_api_piece_is_good(&(blk_piece){.text = letters, .text_bytes = most + 1U}));
    TEST_CHECK(!bk_api_piece_is_good(&(blk_piece){.text = letters, .text_bytes = UINT64_MAX}));
}

int main(void) {
    static const test_case cases[] = {
        TEST_CASE(whole_letters_are_good),
        TEST_CASE(a_piece_of_more_than_two_gigabytes_is_not_good),
    };
    return test_run(cases, sizeof(cases) / sizeof(cases[0]));
}

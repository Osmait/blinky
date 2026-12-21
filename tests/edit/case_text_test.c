#include "edit/case_text.h"

#include "base/letter_case.h"
#include "rules/names.h"
#include "test.h"

#include <stdbool.h>
#include <stddef.h>
#include <stdint.h>
#include <string.h>

static void check(bool is_up, const char *text, const char *expected) {
    uint8_t made[64];
    const bk_name name = {.text = (const uint8_t *)text, .size = (uint32_t)strlen(text)};
    for (uint32_t turn = 0; turn < 2; turn += 1) {
        bk_case_out out = {.to = turn == 0 ? NULL : made, .size = 0};
        if (is_up) bk_case_upper(&out, name, 0, name.size);
        if (!is_up) bk_case_lower(&out, name, 0, name.size, NULL, 0);
        TEST_CHECK(out.size == strlen(expected));
    }
    TEST_CHECK(memcmp(made, expected, strlen(expected)) == 0);
}

static void cases_of_letters(void) {
    check(true, "a\xC3\x9F", "ASS");        // ß is two letters.
    check(false, "A\xCE\xA3", "a\xCF\x82"); // A final sigma.
    check(false,
        "A\xCE\xA3"
        "B",
        "a\xCF\x83"
        "b");                                            // And one that is not.
    check(false, "\xCE\xA3", "\xCF\x83");                // Nor one alone.
    check(true, "\xF0\x90\x90\xA8", "\xF0\x90\x90\x80"); // Four bytes.
}

// Every letter comes out as it went in.
static void letters(void) {
    for (uint32_t point = 0; point <= 0x10FFFFU; point += 1) {
        if (point >= 0xD800U && point < 0xE000U) continue;
        uint8_t bytes[4] = {0};
        bk_case_out out = {.to = bytes, .size = 0};
        bk_case_put(&out, point);
        uint32_t size = 0;
        const bk_name name = {.text = bytes, .size = out.size};
        TEST_CHECK(bk_case_point(name, 0, &size) == point);
        TEST_CHECK(size == out.size);
        TEST_CHECK(bk_case_before(name, size) == 0);
    }
    TEST_CHECK(bk_case_is('A', BK_LETTER_UPPER));
    TEST_CHECK(!bk_case_is('A', BK_LETTER_LOWER | BK_LETTER_NUMBER));
}

int main(void) {
    const test_case cases[] = {TEST_CASE(cases_of_letters), TEST_CASE(letters)};
    return test_run(cases, sizeof(cases) / sizeof(cases[0]));
}

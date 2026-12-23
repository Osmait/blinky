#include "language/tint_write.h"

#include "language/tints.h"
#include "test.h"

#include <stdint.h>
#include <string.h>

static void is_written(const bk_tint *tint, bk_tint_form form, const char *expected) {
    char text[BK_TINT_TEXT_MAX];
    TEST_CHECK(bk_tint_write(tint, form, text) == strlen(expected));
    TEST_CHECK(memcmp(text, expected, strlen(expected)) == 0);
}

// `defaultDocumentColorProvider.test.ts`.
static void the_cases_of_monaco(void) {
    const bk_tint red = {.red = 255, .alpha = 1000};
    is_written(&red, BK_TINT_RGB, "rgb(255, 0, 0)");
    is_written(&red, BK_TINT_HSL, "hsl(0, 100%, 50%)");
    is_written(&red, BK_TINT_HEX, "#ff0000");
    const bk_tint nothing = {.alpha = 0};
    is_written(&nothing, BK_TINT_RGB, "rgba(0, 0, 0, 0)");
    is_written(&nothing, BK_TINT_HSL, "hsla(0, 0%, 0%, 0.00)");
    is_written(&nothing, BK_TINT_HEX, "#00000000");
    const bk_tint dark = {.red = 171, .alpha = 670};
    is_written(&dark, BK_TINT_RGB, "rgba(171, 0, 0, 0.67)");
    is_written(&dark, BK_TINT_HSL, "hsla(0, 100%, 34%, 0.67)");
    is_written(&dark, BK_TINT_HEX, "#ab0000ab");
    const bk_tint gray = {.red = 128, .green = 128, .blue = 128, .alpha = 500};
    is_written(&gray, BK_TINT_HEX, "#80808080");
    const bk_tint purple = {.red = 148, .green = 92, .blue = 166, .alpha = 1000};
    is_written(&purple, BK_TINT_HEX, "#945ca6");
}

// `toFixed(2)`, which looks at the number as it is in binary.
static void the_last_digit(void) {
    static const struct {
        uint16_t alpha;
        const char *text;
    } known[] = {{5, "0.01"}, {15, "0.01"}, {125, "0.13"}, {500, "0.5"}, {994, "0.99"},
        {995, "0.99"}, {996, "1"}, {4, "0"}};
    for (uint32_t index = 0; index < sizeof(known) / sizeof(known[0]); index += 1) {
        char expected[BK_TINT_TEXT_MAX] = "rgba(0, 0, 0, ";
        test_text_add(expected, sizeof(expected), known[index].text);
        test_text_add(expected, sizeof(expected), ")");
        const bk_tint tint = {.alpha = known[index].alpha};
        is_written(&tint, BK_TINT_RGB, expected);
    }
}

static void the_longest(void) {
    const bk_tint tint = {.red = 255, .green = 254, .blue = 255, .alpha = 990};
    is_written(&tint, BK_TINT_RGB, "rgba(255, 254, 255, 0.99)");
    is_written(&tint, BK_TINT_HSL, "hsla(300, 100%, 100%, 0.99)");
}

int main(void) {
    static const test_case cases[] = {
        TEST_CASE(the_cases_of_monaco),
        TEST_CASE(the_last_digit),
        TEST_CASE(the_longest),
    };
    return test_run(cases, sizeof(cases) / sizeof(cases[0]));
}

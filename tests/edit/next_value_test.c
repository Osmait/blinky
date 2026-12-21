#include "edit/next_value.h"

#include "rules/names.h"
#include "test.h"

#include <stdbool.h>
#include <stddef.h>
#include <stdint.h>
#include <stdio.h>
#include <string.h>

typedef struct value_case {
    const char *text;
    const char *next; // NULL for none.
    const char *previous;
} value_case;

static void check(const char *text, bool is_next, const char *wanted) {
    uint8_t value[BK_NEXT_VALUE_MAX];
    const bk_name name = {.text = (const uint8_t *)text, .size = (uint32_t)strlen(text)};
    const uint32_t bytes = bk_next_value(name, is_next, value);
    const uint32_t wanted_bytes = wanted == NULL ? 0U : (uint32_t)strlen(wanted);
    TEST_CHECK(bytes == wanted_bytes);
    TEST_CHECK(bytes == 0 || memcmp(value, wanted, bytes) == 0);
}

static void values_go_around_their_set(void) {
    static const value_case cases[] = {
        {"true", "false", "false"},
        {"False", "True", "True"},
        {"Private", "Public", "WriteOnly"},
        {"WriteOnly", "Private", "Protected"},
        {"private", "public", "protected"},
        {"TRUE", NULL, NULL},
        {"tru", NULL, NULL},
        {"", NULL, NULL},
        {"  ", NULL, NULL},
    };
    for (uint32_t index = 0; index < sizeof(cases) / sizeof(cases[0]); index += 1) {
        check(cases[index].text, true, cases[index].next);
        check(cases[index].text, false, cases[index].previous);
    }
}

// What Monaco answers, except the ones of the next test.
static void numbers_are_one_more_or_less(void) {
    static const value_case cases[] = {
        {"0", "1", NULL},
        {"9", "10", "8"},
        {"-1", "0", "-2"},
        {"1.0", "2", "0"},
        {"1.5", "2.5", "0.5"},
        {"0.5", "1.5", "-0.5"},
        {"-0.5", "0.5", "-1.5"},
        {".25", "1.25", "-0.75"},
        {"5.", "6", "4"},
        {"+7", "8", "6"},
        {"007", "8", "6"},
        {" 12 ", "13", "11"},
        {"\xC2\xA0"
         "3",
            "4", "2"},
        {"1e3", "1001", "999"},
        {"15e-1", "2.5", "0.5"},
        {"1.5e1", "16", "14"},
        {"0x0", "1", NULL},
        {"0x10", NULL, NULL},
        {"1a", NULL, NULL},
        {"1.2.3", NULL, NULL},
        {"-", NULL, NULL},
        {".", NULL, NULL},
        {"1e", NULL, NULL},
        {"- 1", NULL, NULL},
        {"99999", "100000", "99998"},
        {"123456789", "123456790", "123456788"},
    };
    for (uint32_t index = 0; index < sizeof(cases) / sizeof(cases[0]); index += 1) {
        check(cases[index].text, true, cases[index].next);
        check(cases[index].text, false, cases[index].previous);
    }
}

// Monaco rounds down a `double`: 4.35 gives 5.34, and a number of 20 digits loses the last ones.
static void decimals_are_exact(void) {
    check("4.35", true, "5.35");
    check("1.0000001", false, "0.0000001");
    check("12345678901234567890", true, "12345678901234567891");
    check("999999999999999999999", true, "1000000000000000000000");
    // Longer ones are no value.
    check("1e30", true, NULL);
    check("1e400", true, NULL);
    check("1e99999999999", false, NULL);
    check("11111111111111111111111111111111111111111111111111111111111111111111111", true, NULL);
}

// The model: whole numbers in hundredths.
static void hundredths_are_the_model(void) {
    for (int32_t hundredths = -1200; hundredths <= 1200; hundredths += 1) {
        char text[32];
        char wanted[32];
        const int32_t size = hundredths < 0 ? -hundredths : hundredths;
        (void)snprintf(
            text, sizeof(text), "%s%d.%02d", hundredths < 0 ? "-" : "", size / 100, size % 100);
        for (int32_t step = -1; step <= 1; step += 2) {
            const int32_t after = hundredths + (100 * step);
            const int32_t after_size = after < 0 ? -after : after;
            int32_t length = snprintf(wanted, sizeof(wanted), "%s%d.%02d", after < 0 ? "-" : "",
                after_size / 100, after_size % 100);
            while (wanted[length - 1] == '0') length -= 1;
            if (wanted[length - 1] == '.') length -= 1;
            wanted[length] = '\0';
            check(text, step > 0, hundredths == 0 && step < 0 ? NULL : wanted);
        }
    }
}

int main(void) {
    static const test_case cases[] = {
        TEST_CASE(values_go_around_their_set),
        TEST_CASE(numbers_are_one_more_or_less),
        TEST_CASE(decimals_are_exact),
        TEST_CASE(hundredths_are_the_model),
    };
    return test_run(cases, sizeof(cases) / sizeof(cases[0]));
}

#include "features/trigger_letters.h"

#include "rules/names.h"
#include "test.h"

#include <stddef.h>
#include <stdint.h>
#include <string.h>

static bk_name name(const char *text) {
    return (bk_name){.text = (const uint8_t *)text, .size = (uint32_t)strlen(text)};
}

static void once_each(void) {
    bk_trigger_letters letters = {.count = 0};
    TEST_CHECK(bk_trigger_letters_add(&letters, name("};}\xC3\xA9")));
    TEST_CHECK(letters.count == 3);
    TEST_CHECK(bk_trigger_letters_have(&letters, '}'));
    TEST_CHECK(bk_trigger_letters_have(&letters, 0xE9));
    TEST_CHECK(!bk_trigger_letters_have(&letters, 0xC3));
    TEST_CHECK(bk_trigger_letters_add(&letters, name("")));
    TEST_CHECK(letters.count == 3);
}

static void not_too_many(void) {
    char many[BK_TRIGGER_LETTERS_MAX + 1U];
    for (uint32_t index = 0; index < BK_TRIGGER_LETTERS_MAX; index += 1) {
        many[index] = (char)('!' + index);
    }
    many[BK_TRIGGER_LETTERS_MAX] = '\0';
    bk_trigger_letters letters = {.count = 0};
    TEST_CHECK(bk_trigger_letters_add(&letters, name(many)));
    TEST_CHECK(bk_trigger_letters_add(&letters, name("!")));
    TEST_CHECK(!bk_trigger_letters_add(&letters, name("~")));
}

int main(void) {
    static const test_case cases[] = {TEST_CASE(once_each), TEST_CASE(not_too_many)};
    return test_run(cases, sizeof(cases) / sizeof(cases[0]));
}

#include "base/grapheme.h"

#include "test.h"

#include <stdbool.h>
#include <stddef.h>
#include <stdint.h>
#include <stdio.h>
#include <stdlib.h>
#include <string.h>

// One line of `GraphemeBreakTest.txt`: code points, with `÷` where a grapheme ends and `×` where
// it goes on.
static void line_check(char *line) {
    static const char apart[] = "\xC3\xB7";
    static const char together[] = "\xC3\x97";
    bk_grapheme state = {.has_last = false};
    char *rest = NULL;
    const char *word = strtok_r(line, " \t\n", &rest);
    bool is_apart = false;
    uint32_t count = 0;
    while (word != NULL && word[0] != '#') {
        if (strcmp(word, apart) == 0 || strcmp(word, together) == 0) {
            is_apart = strcmp(word, apart) == 0;
        } else {
            // The start of the text also has a mark, and the state says nothing there.
            const uint32_t point = (uint32_t)strtoul(word, NULL, 16);
            TEST_CHECK(bk_grapheme_next(&state, point) == (is_apart && count > 0));
            count += 1;
        }
        word = strtok_r(NULL, " \t\n", &rest);
    }
    TEST_CHECK(count > 0);
}

static void every_case_of_unicode_passes(void) {
    FILE *file = fopen(TEST_UNICODE_FOLDER "/GraphemeBreakTest.txt", "r");
    TEST_CHECK(file != NULL);
    char line[4096];
    uint32_t count = 0;
    while (fgets(line, sizeof(line), file) != NULL) {
        if (line[0] == '#') continue;
        line_check(line);
        count += 1;
    }
    (void)fclose(file);
    TEST_CHECK(count > 700);
}

// If two letters are apart, then no text before them changes it.
static void what_is_apart_never_depends_on_the_text_before(void) {
    static const uint32_t letters[] = {'a', '\r', '\n', 0x200B, 0x0308, 0x200C, 0x200D, 0x1F1E6,
        0x0600, 0x0903, 0x1100, 0x1160, 0x11A8, 0xAC00, 0xAC01, 0x1F600, 0x0915, 0x094D, 0x11A3A,
        0x0301};
    const uint32_t count = sizeof(letters) / sizeof(letters[0]);
    test_random random = {.state = 1};
    bool seen[sizeof(letters) / sizeof(letters[0])][sizeof(letters) / sizeof(letters[0])] = {{0}};
    for (uint32_t round = 0; round < 200000; round += 1) {
        bk_grapheme state = {.has_last = false};
        uint32_t last = 0;
        for (uint32_t step = 0; step < 6; step += 1) {
            const uint32_t next = test_random_next(&random) % count;
            const bool ends = bk_grapheme_next(&state, letters[next]);
            if (step > 0 && bk_grapheme_is_apart(letters[last], letters[next])) TEST_CHECK(ends);
            if (step > 0 && ends) seen[last][next] = true;
            last = next;
        }
    }
    // The other way: what never ends was not called apart, so it is not called so too often.
    for (uint32_t first = 0; first < count; first += 1) {
        for (uint32_t second = 0; second < count; second += 1) {
            if (seen[first][second]) continue;
            TEST_CHECK(!bk_grapheme_is_apart(letters[first], letters[second]));
        }
    }
}

static void what_is_only_a_mark(void) {
    static const uint32_t marks[] = {0x0301, 0x094D, 0x20DD, 0xFE0F, 0x0E31};
    static const uint32_t others[] = {
        'a', '\n', 0xE9, 0x200B, 0x200C, 0x200D, 0x093E, 0x1161, 0x1F1E6, 0x1F3FD, 0x1F600};
    for (uint32_t index = 0; index < sizeof(marks) / sizeof(marks[0]); index += 1) {
        TEST_CHECK(bk_grapheme_is_mark(marks[index]));
    }
    for (uint32_t index = 0; index < sizeof(others) / sizeof(others[0]); index += 1) {
        TEST_CHECK(!bk_grapheme_is_mark(others[index]));
    }
}

static void a_family_and_flags(void) {
    static const uint32_t family[] = {0x1F468, 0x200D, 0x1F469, 0x200D, 0x1F467, 0xFE0F};
    bk_grapheme state = {.has_last = false};
    for (uint32_t index = 0; index < 6; index += 1) {
        TEST_CHECK(!bk_grapheme_next(&state, family[index]));
    }
    TEST_CHECK(bk_grapheme_next(&state, 0x1F1E6));
    TEST_CHECK(!bk_grapheme_next(&state, 0x1F1E6));
    TEST_CHECK(bk_grapheme_next(&state, 0x1F1E6));
    TEST_CHECK(!bk_grapheme_next(&state, 0x1F1E6));
}

static void too_large(void) {
    (void)bk_grapheme_classify(0x110000);
}

static void misuse_stops_the_program(void) {
    TEST_CHECK_ASSERTS(too_large, "point <= 0x10FFFF");
}

int main(void) {
    static const test_case cases[] = {
        TEST_CASE(every_case_of_unicode_passes),
        TEST_CASE(what_is_apart_never_depends_on_the_text_before),
        TEST_CASE(a_family_and_flags),
        TEST_CASE(what_is_only_a_mark),
        TEST_CASE(misuse_stops_the_program),
    };
    return test_run(cases, sizeof(cases) / sizeof(cases[0]));
}

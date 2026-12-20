#include "base/fold.h"

#include "test.h"

#include <stdint.h>
#include <stdio.h>
#include <stdlib.h>
#include <string.h>

#define POINTS 0x110000U
#define LINE_BYTES 512U

static uint32_t expected[POINTS];

// The same file, read in another way than the generator does.
static void expected_fill(void) {
    for (uint32_t point = 0; point < POINTS; point += 1) expected[point] = point;
    FILE *file = fopen(TEST_UNICODE_FOLDER "/CaseFolding.txt", "r");
    TEST_CHECK(file != NULL);
    char line[LINE_BYTES];
    uint32_t count = 0;
    while (fgets(line, sizeof(line), file) != NULL) {
        char *end = NULL;
        const unsigned long point = strtoul(line, &end, 16);
        if (end == line || strncmp(end, "; ", 2) != 0) continue;
        if (end[2] != 'C' && end[2] != 'S') continue;
        TEST_CHECK(point < POINTS);
        expected[point] = (uint32_t)strtoul(&end[4], NULL, 16);
        count += 1;
    }
    TEST_CHECK(fclose(file) == 0);
    TEST_CHECK(count > 1000);
}

static void every_letter_is_the_one_of_unicode(void) {
    expected_fill();
    for (uint32_t point = 0; point < POINTS; point += 1) {
        TEST_CHECK(bk_fold(point) == expected[point]);
    }
}

static void every_letter_knows_the_others(void) {
    expected_fill();
    static uint8_t counts[POINTS];
    for (uint32_t point = 0; point < POINTS; point += 1) counts[expected[point]] += 1;
    for (uint32_t point = 0; point < POINTS; point += 1) {
        // Most letters are alone, and each one looks at the whole table.
        if (counts[expected[point]] == 1 && point % 97U != 0) continue;
        uint32_t letters[BK_FOLD_LETTERS_MAX];
        const uint32_t count = bk_fold_letters(point, letters);
        TEST_CHECK(count == counts[expected[point]]);
        for (uint32_t index = 0; index < count; index += 1) {
            TEST_CHECK(expected[letters[index]] == expected[point]);
            for (uint32_t other = 0; other < index; other += 1) {
                TEST_CHECK(letters[other] != letters[index]);
            }
        }
    }
}

static void the_next_letter_with_another_case(void) {
    expected_fill();
    static uint8_t has_cases[POINTS];
    for (uint32_t point = 0; point < POINTS; point += 1) {
        if (expected[point] == point) continue;
        has_cases[point] = 1;
        has_cases[expected[point]] = 1;
    }
    uint32_t next = BK_FOLD_NONE;
    // Only near the letters that have one: the rest say the same as the one after them.
    for (uint32_t point = POINTS; point > 0; point -= 1) {
        if (has_cases[point - 1U] != 0) next = point - 1U;
        if (next == BK_FOLD_NONE && point % 997U != 0) continue;
        if (next != BK_FOLD_NONE && next - (point - 1U) > 2 && point % 997U != 0) continue;
        TEST_CHECK(bk_fold_next(point - 1U) == next);
    }
}

static void fold_what_is_not_a_letter(void) {
    (void)bk_fold(POINTS);
}

static void misuse_stops_the_program(void) {
    TEST_CHECK_ASSERTS(fold_what_is_not_a_letter, "point <= POINT_MAX");
}

int main(void) {
    static const test_case cases[] = {
        TEST_CASE(every_letter_is_the_one_of_unicode),
        TEST_CASE(every_letter_knows_the_others),
        TEST_CASE(the_next_letter_with_another_case),
        TEST_CASE(misuse_stops_the_program),
    };
    return test_run(cases, sizeof(cases) / sizeof(cases[0]));
}

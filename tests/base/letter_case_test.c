#include "base/letter_case.h"

#include "test.h"

#include <stdbool.h>
#include <stddef.h>
#include <stdint.h>
#include <stdio.h>
#include <stdlib.h>
#include <string.h>

#define POINTS 0x110000U

// The model: every code point, read here from the files of Unicode in another way than
// `tools/unicode` reads them. The classes come from `UnicodeData.txt`, not from the derived file.
typedef struct model_point {
    uint32_t upper[BK_LETTER_CASE_MAX];
    uint32_t lower[BK_LETTER_CASE_MAX];
    uint32_t upper_simple;
    uint32_t lower_simple;
    uint8_t upper_count;
    uint8_t lower_count;
    uint8_t kind;
} model_point;

static model_point model[POINTS];

// The fields of a line split at `;`, in place.
static uint32_t fields_of(char *line, char *fields[16]) {
    char *hash = strchr(line, '#');
    if (hash != NULL) *hash = '\0';
    uint32_t count = 0;
    char *rest = line;
    while (rest != NULL && count < 16U) {
        fields[count] = rest;
        count += 1;
        rest = strchr(rest, ';');
        if (rest != NULL) {
            *rest = '\0';
            rest += 1;
        }
    }
    return count;
}

static uint32_t points_of(const char *text, uint32_t points[BK_LETTER_CASE_MAX]) {
    uint32_t count = 0;
    char *end = NULL;
    for (unsigned long point = strtoul(text, &end, 16); end != text;
        point = strtoul(text, &end, 16)) {
        TEST_CHECK(count < BK_LETTER_CASE_MAX);
        points[count] = (uint32_t)point;
        count += 1;
        text = end;
    }
    return count;
}

static uint8_t class_of(const char *category) {
    uint8_t bits = 0;
    if (category[0] == 'L') bits |= BK_LETTER_LETTER;
    if (category[0] == 'N') bits |= BK_LETTER_NUMBER;
    if (strcmp(category, "Lu") == 0) bits |= BK_LETTER_UPPER;
    if (strcmp(category, "Ll") == 0) bits |= BK_LETTER_LOWER;
    return bits;
}

static FILE *file_open(const char *name) {
    char path[4096];
    (void)snprintf(path, sizeof(path), "%s/%s", TEST_UNICODE_FOLDER, name);
    FILE *file = fopen(path, "r");
    TEST_CHECK(file != NULL);
    return file;
}

static void model_data(void) {
    for (uint32_t point = 0; point < POINTS; point += 1) {
        model[point] = (model_point){.upper = {point}, .lower = {point}};
        model[point].upper_count = 1;
        model[point].lower_count = 1;
    }
    FILE *file = file_open("UnicodeData.txt");
    char line[1024];
    uint32_t first = POINTS; // Of a range, as `<CJK Ideograph, First>`.
    while (fgets(line, sizeof(line), file) != NULL) {
        char *fields[16];
        TEST_CHECK(fields_of(line, fields) >= 15U);
        const uint32_t point = (uint32_t)strtoul(fields[0], NULL, 16);
        TEST_CHECK(point < POINTS);
        const uint8_t kind = class_of(fields[2]);
        if (strstr(fields[1], ", First>") != NULL) first = point;
        const uint32_t start = strstr(fields[1], ", Last>") != NULL ? first : point;
        for (uint32_t at = start; at <= point; at += 1) model[at].kind = kind;
        uint32_t mapped[BK_LETTER_CASE_MAX];
        if (points_of(fields[12], mapped) == 1U) model[point].upper[0] = mapped[0];
        if (points_of(fields[13], mapped) == 1U) model[point].lower[0] = mapped[0];
    }
    for (uint32_t point = 0; point < POINTS; point += 1) {
        model[point].upper_simple = model[point].upper[0];
        model[point].lower_simple = model[point].lower[0];
    }
    (void)fclose(file);
}

static void model_special(void) {
    FILE *file = file_open("SpecialCasing.txt");
    char line[1024];
    while (fgets(line, sizeof(line), file) != NULL) {
        char *fields[16];
        const uint32_t count = fields_of(line, fields);
        if (count < 5U) continue;
        // A condition, as `Final_Sigma` or `tr`, is a fifth field with letters in it.
        if (count > 5U && strspn(fields[4], " ") != strlen(fields[4])) continue;
        const uint32_t point = (uint32_t)strtoul(fields[0], NULL, 16);
        TEST_CHECK(point < POINTS);
        model[point].lower_count = (uint8_t)points_of(fields[1], model[point].lower);
        model[point].upper_count = (uint8_t)points_of(fields[3], model[point].upper);
    }
    (void)fclose(file);
}

static void model_properties(void) {
    FILE *file = file_open("DerivedCoreProperties.txt");
    char line[1024];
    while (fgets(line, sizeof(line), file) != NULL) {
        char *fields[16];
        if (fields_of(line, fields) < 2U) continue;
        char name[64] = "";
        (void)sscanf(fields[1], "%63s", name);
        uint8_t bit = 0;
        if (strcmp(name, "Cased") == 0) bit = BK_LETTER_CASED;
        if (strcmp(name, "Case_Ignorable") == 0) bit = BK_LETTER_CASE_IGNORABLE;
        if (bit == 0) continue;
        char *end = NULL;
        const uint32_t first = (uint32_t)strtoul(fields[0], &end, 16);
        const uint32_t last = strncmp(end, "..", 2) == 0 ? (uint32_t)strtoul(&end[2], NULL, 16)
                                                         : first;
        TEST_CHECK(last < POINTS);
        for (uint32_t point = first; point <= last; point += 1) {
            TEST_CHECK(point < POINTS);
            model[point].kind = (uint8_t)(model[point].kind | bit);
        }
    }
    (void)fclose(file);
}

// Every code point has the kind and the cases that the files of Unicode say.
static void every_code_point_is_as_unicode_says(void) {
    model_data();
    model_special();
    model_properties();
    uint32_t cased = 0;
    for (uint32_t point = 0; point < POINTS; point += 1) {
        const model_point *expected = &model[point];
        TEST_CHECK(bk_letter_class(point) == expected->kind);
        uint32_t letters[BK_LETTER_CASE_MAX];
        TEST_CHECK(bk_letter_upper(point, letters) == expected->upper_count);
        for (uint32_t at = 0; at < expected->upper_count; at += 1) {
            TEST_CHECK(letters[at] == expected->upper[at]);
        }
        TEST_CHECK(bk_letter_lower(point, letters) == expected->lower_count);
        for (uint32_t at = 0; at < expected->lower_count; at += 1) {
            TEST_CHECK(letters[at] == expected->lower[at]);
        }
        TEST_CHECK(bk_letter_upper_simple(point) == expected->upper_simple);
        TEST_CHECK(bk_letter_lower_simple(point) == expected->lower_simple);
        cased += (expected->kind & BK_LETTER_CASED) != 0 ? 1U : 0U;
    }
    TEST_CHECK(cased > 4000U);
}

// A few that people know.
static void known_letters(void) {
    uint32_t letters[BK_LETTER_CASE_MAX];
    TEST_CHECK(bk_letter_upper(0xDF, letters) == 2U); // ß
    TEST_CHECK(letters[0] == 'S');
    TEST_CHECK(letters[1] == 'S');
    TEST_CHECK(bk_letter_lower(0x130, letters) == 2U); // İ
    TEST_CHECK(letters[0] == 'i');
    TEST_CHECK(letters[1] == 0x307U);
    TEST_CHECK(bk_letter_lower(BK_LETTER_SIGMA, letters) == 1U);
    TEST_CHECK(letters[0] == 0x3C3U);
    TEST_CHECK(bk_letter_upper(0x1C5, letters) == 1U); // ǅ
    TEST_CHECK(letters[0] == 0x1C4U);
    TEST_CHECK(bk_letter_lower(0x1C5, letters) == 1U);
    TEST_CHECK(letters[0] == 0x1C6U);
    TEST_CHECK(bk_letter_upper(0x10428, letters) == 1U); // 𐐨, outside the BMP
    TEST_CHECK(letters[0] == 0x10400U);
    TEST_CHECK(bk_letter_upper_simple(0xDF) == 0xDFU);
    TEST_CHECK(bk_letter_lower_simple(0x130) == 'i');
    TEST_CHECK(bk_letter_upper_simple(0x1FB3) == 0x1FBCU); // ᾳ
    TEST_CHECK(bk_letter_class('_') == 0);
    TEST_CHECK(bk_letter_class('\'') == BK_LETTER_CASE_IGNORABLE);
    TEST_CHECK(bk_letter_class('7') == BK_LETTER_NUMBER);
}

int main(void) {
    static const test_case cases[] = {
        TEST_CASE(every_code_point_is_as_unicode_says),
        TEST_CASE(known_letters),
    };
    return test_run(cases, sizeof(cases) / sizeof(cases[0]));
}

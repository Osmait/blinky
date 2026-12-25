#include "rules/pattern_set.h"

#include "base/arena.h"
#include "base/fold.h"
#include "rules/pattern.h"
#include "test.h"

#include <stdalign.h>
#include <stdbool.h>
#include <stdint.h>
#include <stdio.h>
#include <stdlib.h>
#include <string.h>

#define RANGES_MAX 4000U
#define POINTS 2000U // Of the simple version. All the letters of Latin and Greek are there.

static alignas(BK_ARENA_ALIGNMENT_BYTES_MAX) uint8_t memory[(2U * RANGES_MAX * 8U) + 128U];
static bool expected[POINTS];

static void drafts_open(bk_set_draft *one, bk_set_draft *other) {
    bk_arena arena = bk_arena_open(memory, sizeof(memory));
    *one = bk_set_draft_create(&arena, RANGES_MAX);
    *other = bk_set_draft_create(&arena, RANGES_MAX);
}

static bool draft_has(const bk_set_draft *draft, uint32_t letter) {
    for (uint32_t index = 0; index < draft->count; index += 1) {
        if (draft->ranges[index].first <= letter && letter <= draft->ranges[index].last)
            return true;
    }
    return false;
}

static void draft_check(bk_set_draft *draft) {
    bk_set_draft_sort(draft);
    TEST_CHECK(!draft->is_full);
    for (uint32_t index = 1; index < draft->count; index += 1) {
        // In order, and with something in between.
        TEST_CHECK(draft->ranges[index - 1U].last + 1U < draft->ranges[index].first);
    }
    for (uint32_t letter = 0; letter < POINTS; letter += 1) {
        TEST_CHECK(draft_has(draft, letter) == expected[letter]);
    }
}

static void ranges_in_any_order_are_a_set(void) {
    test_random random = {.state = 2};
    for (uint32_t round = 0; round < 300; round += 1) {
        bk_set_draft draft;
        bk_set_draft other;
        drafts_open(&draft, &other);
        (void)memset(expected, 0, sizeof(expected));
        for (uint32_t count = test_random_next(&random) % 30U; count > 0; count -= 1) {
            const uint32_t first = test_random_next(&random) % (POINTS - 60U);
            const uint32_t last = first + (test_random_next(&random) % 60U);
            bk_set_draft_add(&other, first, last);
            for (uint32_t letter = first; letter <= last; letter += 1) expected[letter] = true;
        }
        const bool is_negated = round % 2U == 0;
        bk_set_draft_join(&draft, &other, is_negated);
        for (uint32_t letter = 0; letter < POINTS && is_negated; letter += 1) {
            expected[letter] = !expected[letter];
        }
        draft_check(&draft);
        TEST_CHECK(draft_has(&draft, BK_PATTERN_POINT_MAX) == is_negated);
    }
}

static void the_other_cases_come_too(void) {
    test_random random = {.state = 3};
    for (uint32_t round = 0; round < 200; round += 1) {
        bk_set_draft draft;
        bk_set_draft other;
        drafts_open(&draft, &other);
        const uint32_t first = test_random_next(&random) % (POINTS - 100U);
        const uint32_t last = first + (test_random_next(&random) % 100U);
        bk_set_draft_add(&draft, first, last);
        bk_set_draft_add_cases(&draft, true);
        (void)memset(expected, 0, sizeof(expected));
        for (uint32_t letter = 0; letter < POINTS; letter += 1) {
            for (uint32_t same = first; same <= last; same += 1) {
                if (bk_fold(same) == bk_fold(letter)) expected[letter] = true;
            }
        }
        draft_check(&draft);
    }
}

// Whether a set of one letter, alone or with another one, has a letter after its cases came.
static void cases_have(uint32_t letter, uint32_t other, bool is_unicode, bool is_there) {
    for (uint32_t more = 0; more < 2U; more += 1) {
        bk_set_draft draft;
        bk_set_draft unused;
        drafts_open(&draft, &unused);
        bk_set_draft_add(&draft, letter, letter);
        if (more > 0) bk_set_draft_add(&draft, 1, 1);
        bk_set_draft_add_cases(&draft, is_unicode);
        TEST_CHECK(draft_has(&draft, letter));
        TEST_CHECK(draft_has(&draft, other) == is_there);
    }
    TEST_CHECK(bk_set_letters_are_same(letter, other, is_unicode) == is_there);
}

// What V8 answers for each pair, in both directions. With `u` all of them are the same one.
static void without_u_capitals_are_compared(void) {
    static const struct {
        uint32_t letter;
        uint32_t other;
        bool is_same; // Without `u`.
    } pairs[] = {{'K', 'k', true}, {0x3B2, 0x3D0, true}, {0xB5, 0x3BC, true}, {0x3C2, 0x3C3, true},
        {0x1FBE, 0x399, true}, {0x1E60, 0x1E9B, true}, {'k', 0x212A, false}, {'s', 0x17F, false},
        {0xDF, 0x1E9E, false}, {0x1F80, 0x1F88, false},
        // Their capitals are three letters, and two.
        {0x390, 0x1FD3, false}, {0x3B0, 0x1FE3, false}, {0xFB05, 0xFB06, false},
        // Two units each, and half a letter has no other case.
        {0x10400, 0x10428, false}, {0x1E900, 0x1E922, false}};
    for (uint32_t index = 0; index < sizeof(pairs) / sizeof(pairs[0]); index += 1) {
        cases_have(pairs[index].letter, pairs[index].other, false, pairs[index].is_same);
        cases_have(pairs[index].other, pairs[index].letter, false, pairs[index].is_same);
        cases_have(pairs[index].letter, pairs[index].other, true, true);
        cases_have(pairs[index].other, pairs[index].letter, true, true);
    }
}

static void names_are_found(void) {
    bk_set_draft draft;
    bk_set_draft other;
    drafts_open(&draft, &other);
    TEST_CHECK(bk_set_draft_add_property(&draft, (const uint8_t *)"Lu", 2));
    TEST_CHECK(draft_has(&draft, 'A'));
    TEST_CHECK(!draft_has(&draft, 'a'));
    TEST_CHECK(draft_has(&draft, 0xD1));
    TEST_CHECK(!bk_set_draft_add_property(&draft, (const uint8_t *)"Lux", 3));
    TEST_CHECK(!bk_set_draft_add_property(&draft, (const uint8_t *)"sc=", 3));
    TEST_CHECK(!bk_set_draft_add_property(&draft, (const uint8_t *)"Greek", 5));
    TEST_CHECK(!bk_set_draft_add_property(&draft, (const uint8_t *)"gc=Greek", 8));
    TEST_CHECK(!bk_set_draft_add_property(&draft, (const uint8_t *)"Math=Y", 6));
    TEST_CHECK(!bk_set_draft_add_property(&draft, (const uint8_t *)"Number", 5));
    TEST_CHECK(bk_set_draft_add_property(&draft, (const uint8_t *)"Number", 6));
    TEST_CHECK(draft_has(&draft, '7'));
}

// Marks the letters with a value in a file of Unicode, as `0041..005A ; Lu # name`.
static void file_mark(const char *name, const char *value, bool *marks) {
    char path[512];
    (void)snprintf(path, sizeof(path), "%s/%s", TEST_UNICODE_FOLDER, name);
    FILE *file = fopen(path, "r");
    TEST_CHECK(file != NULL);
    char line[1024];
    uint32_t found = 0;
    while (fgets(line, sizeof(line), file) != NULL) {
        char *after = strchr(line, ';');
        if (line[0] == '#' || after == NULL) continue;
        after += 1U + strspn(&after[1], " ");
        const size_t size = strcspn(after, " ;#\n");
        if (size != strlen(value) || memcmp(after, value, size) != 0) continue;
        char *end = NULL;
        const uint32_t first = (uint32_t)strtoul(line, &end, 16);
        const uint32_t last = *end == '.' ? (uint32_t)strtoul(&end[2], NULL, 16) : first;
        TEST_CHECK(last <= BK_PATTERN_POINT_MAX);
        for (uint32_t letter = first; letter <= last && letter <= BK_PATTERN_POINT_MAX; letter += 1)
            marks[letter] = true;
        found += 1;
    }
    TEST_CHECK(found > 0);
    (void)fclose(file);
}

static void properties_are_the_ones_of_the_files(void) {
    static const struct {
        const char *file;
        const char *value;
        const char *name;
    } checks[] = {
        {"DerivedGeneralCategory.txt", "Lu", "gc=Uppercase_Letter"},
        {"DerivedGeneralCategory.txt", "Cn", "Unassigned"},
        {"Scripts.txt", "Greek", "Script=Grek"},
        {"Scripts.txt", "Common", "sc=Common"},
        {"PropList.txt", "White_Space", "space"},
        {"PropList.txt", "Dash", "Dash"},
        {"DerivedCoreProperties.txt", "Grapheme_Base", "Gr_Base"},
        {"DerivedNormalizationProps.txt", "Changes_When_NFKC_Casefolded", "CWKCF"},
        {"emoji-data.txt", "Emoji", "Emoji"},
        // The last ones are together.
        {"DerivedGeneralCategory.txt", "Zs", NULL},
        {"DerivedGeneralCategory.txt", "Zl", NULL},
        {"DerivedGeneralCategory.txt", "Zp", "Separator"},
    };
    static bool marks[BK_PATTERN_POINT_MAX + 1U];
    for (uint32_t index = 0; index < sizeof(checks) / sizeof(checks[0]); index += 1) {
        file_mark(checks[index].file, checks[index].value, marks);
        const char *name = checks[index].name;
        if (name == NULL) continue;
        bk_set_draft draft;
        bk_set_draft other;
        drafts_open(&draft, &other);
        TEST_CHECK(
            bk_set_draft_add_property(&draft, (const uint8_t *)name, (uint32_t)strlen(name)));
        uint32_t letter = 0;
        for (uint32_t at = 0; at < draft.count; at += 1) {
            for (; letter < draft.ranges[at].first; letter += 1) TEST_CHECK(!marks[letter]);
            for (; letter <= draft.ranges[at].last; letter += 1) TEST_CHECK(marks[letter]);
        }
        for (; letter <= BK_PATTERN_POINT_MAX; letter += 1) TEST_CHECK(!marks[letter]);
        (void)memset(marks, 0, sizeof(marks));
    }
}

// A script has some letters more if the ones that are of many count.
static void a_letter_may_have_many_scripts(void) {
    bk_set_draft draft;
    bk_set_draft other;
    drafts_open(&draft, &other);
    TEST_CHECK(bk_set_draft_add_property(&draft, (const uint8_t *)"sc=Deva", 7));
    TEST_CHECK(bk_set_draft_add_property(&other, (const uint8_t *)"scx=Deva", 8));
    TEST_CHECK(draft_has(&draft, 0x905));
    TEST_CHECK(draft_has(&other, 0x905));
    TEST_CHECK(!draft_has(&draft, 0x964)); // It ends a sentence in many of them.
    TEST_CHECK(draft_has(&other, 0x964));
}

static void what_does_not_fit_is_said(void) {
    bk_set_draft draft;
    bk_set_draft other;
    drafts_open(&draft, &other);
    for (uint32_t index = 0; index <= RANGES_MAX; index += 1) {
        TEST_CHECK(!draft.is_full);
        bk_set_draft_add(&draft, index * 2U, index * 2U);
    }
    TEST_CHECK(draft.is_full);
    bk_set_draft_join(&other, &draft, false);
    TEST_CHECK(other.is_full);
    bk_set_draft_clear(&draft);
    TEST_CHECK(!draft.is_full);
}

static void add_a_range_the_wrong_way_around(void) {
    bk_set_draft draft;
    bk_set_draft other;
    drafts_open(&draft, &other);
    bk_set_draft_add(&draft, 2, 1);
}

static void misuse_stops_the_program(void) {
    TEST_CHECK_ASSERTS(add_a_range_the_wrong_way_around, "first <= last");
}

int main(void) {
    static const test_case cases[] = {
        TEST_CASE(ranges_in_any_order_are_a_set),
        TEST_CASE(the_other_cases_come_too),
        TEST_CASE(without_u_capitals_are_compared),
        TEST_CASE(names_are_found),
        TEST_CASE(properties_are_the_ones_of_the_files),
        TEST_CASE(a_letter_may_have_many_scripts),
        TEST_CASE(what_does_not_fit_is_said),
        TEST_CASE(misuse_stops_the_program),
    };
    return test_run(cases, sizeof(cases) / sizeof(cases[0]));
}

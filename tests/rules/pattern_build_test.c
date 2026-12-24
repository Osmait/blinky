#include "rules/pattern_build.h"

#include "base/arena.h"
#include "rules/pattern.h"
#include "rules/pattern_match.h"
#include "rules/pattern_parse.h"
#include "rules/workshop.h"
#include "test.h"

#include <stdalign.h>
#include <stdbool.h>
#include <stddef.h>
#include <stdint.h>
#include <string.h>

static bool starts_with(const bk_pattern *pattern, char letter) {
    const uint8_t byte = (uint8_t)letter;
    return ((pattern->first[byte >> 6U] >> (byte & 63U)) & 1U) != 0;
}

// A copy lives after the workshop makes another one.
static void a_copy_is_the_same_pattern(void) {
    static alignas(BK_ARENA_ALIGNMENT_BYTES_MAX) uint8_t memory[4096];
    workshop *self = workshop_open();
    const bk_pattern made = workshop_compile(self, "(\\w+|[\xC3\xA0-\xC3\xBC])=\\1", 0);
    bk_arena measure = bk_arena_measure();
    (void)bk_pattern_copy(&measure, &made);
    TEST_CHECK(measure.used_bytes <= sizeof(memory));
    bk_arena arena = bk_arena_open(memory, measure.used_bytes);
    const bk_pattern copy = bk_pattern_copy(&arena, &made);
    TEST_CHECK(arena.used_bytes == measure.used_bytes);
    (void)workshop_compile(self, "another[^x]+|one", 0);
    uint32_t places[2U * BK_PATTERN_GROUPS_MAX];
    const bk_pattern_text where = {
        .text = (const uint8_t *)"-ab=ab \xC3\xB1=\xC3\xB1", .size_bytes = 12, .from = 7};
    self->room.steps_left = 10000;
    TEST_CHECK(bk_pattern_match(&copy, &self->room, &where, places) == BK_MATCH_FOUND);
    TEST_CHECK(places[0] == 7);
    TEST_CHECK(places[1] == 12);
}

static void the_first_byte_is_known(void) {
    workshop *self = workshop_open();
    bk_pattern pattern = workshop_compile(self, "(?:ab|c?d|(?=x)y)z", 0);
    TEST_CHECK(!pattern.may_be_empty);
    TEST_CHECK(starts_with(&pattern, 'a'));
    TEST_CHECK(starts_with(&pattern, 'c'));
    TEST_CHECK(starts_with(&pattern, 'd'));
    TEST_CHECK(starts_with(&pattern, 'y'));
    TEST_CHECK(!starts_with(&pattern, 'b'));
    TEST_CHECK(!starts_with(&pattern, 'z'));
    pattern = workshop_compile(self, "a*(?:b|)", 0);
    TEST_CHECK(pattern.may_be_empty);
}

// `(?:(?:a{9}){9}){9}` would be 729 steps, and one more level does not fit.
static void what_does_not_fit_is_said(void) {
    workshop *self = workshop_open();
    static const char good[] = "(?:(?:(?:ab){9}){9}){9}";
    static const char large[] = "(?:(?:(?:(?:ab){9}){9}){9}){9}";
    bk_pattern pattern;
    TEST_CHECK(bk_pattern_compile(&self->shop, (const uint8_t *)good, sizeof(good) - 1U, 0,
                   &pattern) == BK_PATTERN_GOOD);
    TEST_CHECK(bk_pattern_compile(&self->shop, (const uint8_t *)large, sizeof(large) - 1U, 0,
                   &pattern) == BK_PATTERN_TOO_LARGE);
}

// A repetition of nothing adds nothing, so its turns are not gone over. One by one, these would
// take hours (#14).
static void repetitions_of_nothing(void) {
    workshop *self = workshop_open();
    bk_pattern pattern = workshop_compile(
        self, "(?:(?:(?:(?:(?:){1000}){1000}){1000}){1000}){1000}", 0);
    TEST_CHECK(pattern.ops_count == 1);
    pattern = workshop_compile(self, "(?:(?:(?:){1000}){1000}a){3}", 0);
    TEST_CHECK(pattern.ops_count == 4);
    // The turns that may not be there still ask whether they took something.
    pattern = workshop_compile(self, "(?:(?:){1000}){2,3}b", 0);
    TEST_CHECK(pattern.ops_count > 2);
}

static void compile_without_a_place_for_it(void) {
    (void)bk_pattern_compile(&workshop_open()->shop, NULL, 0, 0, NULL);
}

static void misuse_stops_the_program(void) {
    TEST_CHECK_ASSERTS(compile_without_a_place_for_it, "made != NULL");
}

int main(void) {
    static const test_case cases[] = {
        TEST_CASE(a_copy_is_the_same_pattern),
        TEST_CASE(the_first_byte_is_known),
        TEST_CASE(what_does_not_fit_is_said),
        TEST_CASE(repetitions_of_nothing),
        TEST_CASE(misuse_stops_the_program),
    };
    return test_run(cases, sizeof(cases) / sizeof(cases[0]));
}

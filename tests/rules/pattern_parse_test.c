#include "rules/pattern_parse.h"

#include "base/arena.h"
#include "rules/pattern.h"
#include "rules/workshop.h"
#include "test.h"

#include <stdalign.h>
#include <stddef.h>
#include <stdint.h>
#include <string.h>

static bk_pattern_error error_of(workshop *self, const char *source, uint32_t flags) {
    const uint16_t root = bk_pattern_parse(
        &self->shop, (const uint8_t *)source, (uint32_t)strlen(source), flags);
    TEST_CHECK((root == BK_NODE_NONE) == (self->shop.error != BK_PATTERN_GOOD));
    return self->shop.error;
}

// V8 says the same of each one, except that it knows the ones that here are unknown.
static void what_is_wrong_is_said(void) {
    static const char *const wrong[] = {"(", ")", "a)", "(a", "[", "[a", "*", "a**", "+a", "?",
        "a{2,1}", "[b-a]", "\\", "(?<=a)*", "^*", "\\b+", "(?<>a)", "(?<a", "\xFF", "(?i)",
        "(?ii:a)", "(?i-i:a)", "(?-:a)", "(?x:a)", "(?i", "(?i--s:a)", "(?<1>a)", "(?<a>b)\\k<c>",
        "(?<1a>x)", "{1}", "{1,}", "{1,2}", "a{2}{3}", "a{2}?{3}", "a|{2}", "({2})", "a*{2}"};
    static const char *const wrong_unicode[] = {"{", "}", "]", "[\\w-x]", "\\p", "\\p{L", "(?=a)*",
        "a{1", "x{", "\\1", "\\01", "\\8", "\\k", "\\p{Emoji=Y}", "\\p{Letters}", "\\u{110000}",
        "\\x1", "\\a", "\\-", "\\c1", "[\\c1]"};
    // A brace that does not say how many times is a letter.
    static const char *const good[] = {"{", "{}", "{a}", "{,5}", "{1", "a{,5}{", "x{a}{1}", "\\-"};
    static const char *const unknown[] = {"(?<a>b)(?<a>c)", "(?<\\u0061>b)"};
    workshop *self = workshop_open();
    for (uint32_t index = 0; index < sizeof(wrong) / sizeof(wrong[0]); index += 1) {
        TEST_CHECK(error_of(self, wrong[index], 0) == BK_PATTERN_WRONG);
        TEST_CHECK(error_of(self, wrong[index], BK_PATTERN_UNICODE) == BK_PATTERN_WRONG);
    }
    for (uint32_t index = 0; index < sizeof(wrong_unicode) / sizeof(wrong_unicode[0]); index += 1) {
        TEST_CHECK(error_of(self, wrong_unicode[index], BK_PATTERN_UNICODE) == BK_PATTERN_WRONG);
    }
    for (uint32_t index = 0; index < sizeof(unknown) / sizeof(unknown[0]); index += 1) {
        TEST_CHECK(error_of(self, unknown[index], 0) == BK_PATTERN_UNKNOWN);
    }
    for (uint32_t index = 0; index < sizeof(good) / sizeof(good[0]); index += 1) {
        TEST_CHECK(error_of(self, good[index], 0) == BK_PATTERN_GOOD);
    }
    TEST_CHECK(error_of(self, "", 0) == BK_PATTERN_GOOD);
    // A zero is a letter as any other one.
    const uint8_t zero[] = {'\\', 0};
    TEST_CHECK(bk_pattern_parse(&self->shop, zero, 2, 0) != BK_NODE_NONE);
    TEST_CHECK(bk_pattern_parse(&self->shop, zero, 2, BK_PATTERN_UNICODE) == BK_NODE_NONE);
}

static void what_is_too_large_is_said(void) {
    workshop *self = workshop_open();
    char deep[(4U * BK_PATTERN_DEPTH_MAX) + 1U];
    // The whole pattern is one level.
    for (uint32_t depth = BK_PATTERN_DEPTH_MAX - 1U; depth <= BK_PATTERN_DEPTH_MAX; depth += 1) {
        for (uint32_t level = 0; level < depth; level += 1) {
            (void)memcpy(&deep[(size_t)level * 3U], "(?:", 3);
            deep[((size_t)depth * 3U) + level] = ')';
        }
        deep[(size_t)depth * 4U] = '\0';
        const bk_pattern_error error = error_of(self, deep, 0);
        TEST_CHECK(
            error == (depth == BK_PATTERN_DEPTH_MAX ? BK_PATTERN_TOO_LARGE : BK_PATTERN_GOOD));
    }
    char groups[(2U * BK_PATTERN_GROUPS_MAX) + 1U] = "";
    for (uint32_t index = 0; index < BK_PATTERN_GROUPS_MAX; index += 1) {
        TEST_CHECK(error_of(self, groups, 0) == BK_PATTERN_GOOD); // With one less.
        groups[(size_t)index * 2U] = '(';
        groups[((size_t)index * 2U) + 1U] = ')';
        groups[((size_t)index * 2U) + 2U] = '\0';
    }
    TEST_CHECK(error_of(self, groups, 0) == BK_PATTERN_TOO_LARGE);
    // One letter is counted, and anything else is written as many times as it says.
    TEST_CHECK(error_of(self, "a{1001}[b-d]{0,65534}(?:.){65534,}", 0) == BK_PATTERN_GOOD);
    TEST_CHECK(error_of(self, "a{65535}", 0) == BK_PATTERN_TOO_LARGE);
    TEST_CHECK(error_of(self, "a{1,65535}", 0) == BK_PATTERN_TOO_LARGE);
    TEST_CHECK(error_of(self, "(a){1000}", 0) == BK_PATTERN_GOOD);
    TEST_CHECK(error_of(self, "(a){1001}", 0) == BK_PATTERN_TOO_LARGE);
    TEST_CHECK(error_of(self, "(?:ab){0,1001}", 0) == BK_PATTERN_TOO_LARGE);
}

static void every_limit_of_the_workshop_is_an_answer(void) {
    static alignas(BK_ARENA_ALIGNMENT_BYTES_MAX) uint8_t memory[1U << 18U];
    static const bk_pattern_limits limits[] = {
        {.nodes_max = 3, .ops_max = 100, .sets_max = 100, .ranges_max = 100, .drafts_max = 50},
        {.nodes_max = 100, .ops_max = 100, .sets_max = 2, .ranges_max = 100, .drafts_max = 50},
        {.nodes_max = 100, .ops_max = 100, .sets_max = 100, .ranges_max = 1, .drafts_max = 50},
    };
    for (uint32_t index = 0; index < sizeof(limits) / sizeof(limits[0]); index += 1) {
        bk_arena arena = bk_arena_open(memory, sizeof(memory));
        bk_pattern_workshop shop = bk_pattern_workshop_create(&arena, &limits[index]);
        static const uint8_t source[] = "[a\xC3\xB1][b\xC3\xA1]c";
        TEST_CHECK(bk_pattern_parse(&shop, source, sizeof(source) - 1U, 0) == BK_NODE_NONE);
        TEST_CHECK(shop.error == BK_PATTERN_TOO_LARGE);
        TEST_CHECK(bk_pattern_parse(&shop, source, 1, 0) == BK_NODE_NONE);
        TEST_CHECK(shop.error == BK_PATTERN_WRONG);
        TEST_CHECK(bk_pattern_parse(&shop, &source[sizeof(source) - 2U], 1, 0) != BK_NODE_NONE);
    }
}

static void fail_without_an_error(void) {
    (void)bk_pattern_fail(&workshop_open()->shop, BK_PATTERN_GOOD);
}

static void misuse_stops_the_program(void) {
    TEST_CHECK_ASSERTS(fail_without_an_error, "error != BK_PATTERN_GOOD");
}

int main(void) {
    static const test_case cases[] = {
        TEST_CASE(what_is_wrong_is_said),
        TEST_CASE(what_is_too_large_is_said),
        TEST_CASE(every_limit_of_the_workshop_is_an_answer),
        TEST_CASE(misuse_stops_the_program),
    };
    return test_run(cases, sizeof(cases) / sizeof(cases[0]));
}

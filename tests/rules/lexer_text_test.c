#include "rules/lexer_text.h"

#include "rules/colours.h"
#include "rules/grammar.h"
#include "rules/lexer.h"
#include "rules/names.h"
#include "rules/pattern.h"
#include "rules/pattern_match.h"
#include "test.h"
#include "text/app.h"

#include <stdbool.h>
#include <stddef.h>
#include <stdint.h>
#include <string.h>

static app_memory memory;
static bk_languages *languages;
static bk_lexer lexer;

static bk_name name_of(const char *text) {
    return (bk_name){.text = (const uint8_t *)text, .size = (uint32_t)strlen(text)};
}

static void lexer_open(void) {
    if (languages == NULL) languages = colours_languages(&memory);
    const bk_lexer_limits limits = bk_lexer_limits_usual();
    colours_lexer(languages, &limits, 0, &lexer);
}

// `Key=value` with three groups, and the last one did not take part.
static bk_lexer_match match_make(const char *language) {
    return (bk_lexer_match){.language = colours_language(languages, language),
        .state_name = bk_lexer_name_add(&lexer, name_of("tag.Div.x")),
        .text = (const uint8_t *)"Key=value",
        .text_bytes = 9,
        .groups = 4,
        .places = {0, 9, 0, 3, 4, 9, BK_PLACE_NONE, BK_PLACE_NONE},
        .whole = name_of("Key=value")};
}

static void replaced_is(const bk_lexer_match *match, const char *from, const char *expected) {
    bk_name replaced;
    const uint32_t name = bk_lexer_name_add(&lexer, name_of(from));
    TEST_CHECK(bk_lexer_replace(&lexer, match, name, &replaced));
    TEST_CHECK(replaced.size == strlen(expected));
    TEST_CHECK(memcmp(replaced.text, expected, replaced.size) == 0);
}

static void every_dollar_is_replaced(void) {
    lexer_open();
    bk_lexer_match match = match_make("cpp");
    replaced_is(&match, "a.$1.$2", "a.Key.value");
    replaced_is(&match, "$S2-$s3-$S0", "Div-x-tag.Div.x");
    replaced_is(&match, "[$9][$S9]", "[][]");
    replaced_is(&match, "x.$3", "x.undefined"); // What Monaco writes.
    replaced_is(&match, "$#/$$/$0/$", "Key=value/$/Key=value/$");
    replaced_is(&match, "$x$S", "$x$S");
    // In a grammar that ignores the case, what is put there has no capitals.
    match = match_make("sql");
    replaced_is(&match, "A$1$S2", "Akeydiv");
}

static const bk_rule *rule_late(const bk_language *language, uint32_t *index) {
    for (*index = 0; *index < language->rules_count; *index += 1) {
        if ((language->rules[*index].flags & BK_RULE_LATE) != 0) return &language->rules[*index];
    }
    TEST_CHECK(false);
    return NULL;
}

// The end of a raw string of C++ depends on how it started. What was made is used again, until
// there are too many.
static void patterns_are_made_for_a_state(void) {
    lexer_open();
    const uint32_t language = colours_language(languages, "cpp");
    uint32_t rule = 0;
    (void)rule_late(&languages->languages[language], &rule);
    char name[] = "raw.A(";
    for (uint32_t turn = 0; turn < 3U * BK_LEXER_LATE_MAX; turn += 1) {
        name[4] = (char)('A' + (turn % 26U));
        const uint32_t state = bk_lexer_name_add(&lexer, name_of(name));
        const bk_pattern *pattern = bk_lexer_late_rule(&lexer, language, rule, false, state);
        TEST_CHECK(pattern != NULL);
        TEST_CHECK(bk_lexer_late_rule(&lexer, language, rule, false, state) == pattern);
        char text[] = "x)A(\"";
        text[2] = name[4];
        uint32_t places[2U * BK_PATTERN_GROUPS_MAX];
        const bk_pattern_text where = {.text = (const uint8_t *)text, .size_bytes = 5};
        lexer.room.steps_left = 1000;
        // It starts with `^`, so it only matches where it ends.
        const bk_match_result result = bk_pattern_match(pattern, &lexer.room, &where, places);
        TEST_CHECK(result != BK_MATCH_GAVE_UP);
    }
}

static void replace_without_a_state(void) {
    lexer_open();
    bk_lexer_match match = match_make("cpp");
    match.state_name = BK_NAME_NONE;
    bk_name replaced;
    (void)bk_lexer_replace(&lexer, &match, 0, &replaced);
}

static void misuse_stops_the_program(void) {
    TEST_CHECK_ASSERTS(replace_without_a_state, "state_name != BK_NAME_NONE");
}

int main(void) {
    static const test_case cases[] = {
        TEST_CASE(every_dollar_is_replaced),
        TEST_CASE(patterns_are_made_for_a_state),
        TEST_CASE(misuse_stops_the_program),
    };
    return test_run(cases, sizeof(cases) / sizeof(cases[0]));
}

#include "rules/lexer_cut.h"

#include "blinky.h"

#include "rules/colours.h"
#include "rules/grammar.h"
#include "rules/lexer.h"
#include "rules/lexer_line.h"
#include "test.h"
#include "text/app.h"

#include <stdbool.h>
#include <stdint.h>
#include <string.h>

#define LINE_BYTES 4000U
#define TOKENS_MAX 4096U

static app_memory memory;
static bk_languages *languages;
static bk_lexer lexer;
static uint8_t text[LINE_BYTES + 16U];
static blk_token tokens[TOKENS_MAX];

static void lexer_open(void) {
    const bk_lexer_limits limits = bk_lexer_limits_usual();
    if (languages == NULL) languages = colours_languages(&memory);
    colours_lexer(languages, &limits, 0, &lexer);
}

static bk_lexer_line_cut cut_of(uint32_t state, const char *piece, uint32_t times) {
    const uint32_t size = (uint32_t)strlen(piece);
    TEST_CHECK(size * times <= LINE_BYTES);
    for (uint32_t index = 0; index < times; index += 1) {
        for (uint32_t at = 0; at < size; at += 1) text[(index * size) + at] = (uint8_t)piece[at];
    }
    return (bk_lexer_line_cut){.text = text,
        .size_bytes = size * times,
        .state = state,
        .tokens = tokens,
        .tokens_max = TOKENS_MAX};
}

// Every language, with lines that have some of everything.
static void a_line_that_is_cut_has_the_colours_of_all_of_it(void) {
    static const char *const pieces[] = {"(", ")", "[a]", "{", "}", " ", "if", "x", "7", "/*", "*/",
        "//", "/", "\"", "'", "`", "${", "#", "<b>", "</b>", "<script>", "é", "\\", "=", ";",
        "f(x)", " y ", "\t", "1.5e", "<!--", "-->"};
    const uint32_t pieces_count = sizeof(pieces) / sizeof(pieces[0]);
    lexer_open();
    test_random random = {.state = 515};
    uint32_t kept = 0;
    uint32_t cuts = 0;
    for (uint32_t round = 0; round < 24U * languages->count; round += 1) {
        const uint32_t language = round % languages->count;
        // A short one is faster, and shows more of what two pieces side by side do.
        const uint32_t most = round % 24U == 0 ? 300U : 14U + (test_random_next(&random) % 30U);
        // Some lines have only a few pieces, and nearly all of their cuts change nothing.
        const uint32_t first = test_random_next(&random) % pieces_count;
        const uint32_t some = 1U + (test_random_next(&random) % pieces_count);
        uint32_t size = 0;
        while (size < most) {
            const uint32_t which = (first + (test_random_next(&random) % some)) % pieces_count;
            const uint32_t bytes = (uint32_t)strlen(pieces[which]);
            for (uint32_t at = 0; at < bytes; at += 1) text[size + at] = (uint8_t)pieces[which][at];
            size += bytes;
        }
        const uint32_t state = bk_lexer_start(&lexer, language);
        const bk_line_text line = {.text = text, .size_bytes = size, .has_newline = true};
        kept += colours_cuts_check(&lexer, state, &line, &random);
        cuts += 40U;
        bk_lexer_clear(&lexer);
    }
    TEST_CHECK(kept > cuts / 4U);
}

// One pair after the other, from both ends, and it never reads the line again.
static void every_pair_of_a_line_goes(void) {
    lexer_open();
    static bk_lexer_marks marks;
    const uint32_t language = colours_language(languages, "typescript");
    const uint32_t state = bk_lexer_start(&lexer, language);
    bk_lexer_line_cut cut = cut_of(state, "(a)[7] ", 500);
    TEST_CHECK(bk_lexer_marks_open(&lexer, &cut, &marks));
    TEST_CHECK(marks.count > 60);
    TEST_CHECK(marks.count < BK_LEXER_MARKS_MAX);
    for (uint32_t pair = 0; pair < 499U; pair += 1) {
        const uint32_t size = cut.size_bytes;
        // The first bracket that is left.
        uint32_t at = 0;
        while (at < LINE_BYTES && strchr("()[]", text[at]) == NULL) at += 1;
        TEST_CHECK(bk_lexer_line_keeps(&lexer, &cut, &marks, at, at + 1U));
        TEST_CHECK(cut.size_bytes == size - 1U);
        // And the last one.
        uint32_t last = 0;
        for (at = 0; at < cut.size_bytes && at < LINE_BYTES; at += 1) {
            if (strchr("()[]", text[at]) != NULL) last = at;
        }
        TEST_CHECK(bk_lexer_line_keeps(&lexer, &cut, &marks, last, last + 1U));
    }
}

// What is left has another colour, or the state after the line is another one.
static void a_cut_that_changes_something_is_seen(void) {
    static const struct {
        const char *text;
        uint32_t at;
        bool keeps;
    } cases[] = {
        {"f(x) + y", 1, true},
        {"/(* x", 1, false},
        {"x */( y", 2, true},
        {"/(/ a", 1, false},
        {"'a' (", 4, true},
        {"'(a' b", 0, false},
        {"i(f", 1, true},
        {"(", 0, false}, // Nothing is left to compare: it reads the line.
    };
    lexer_open();
    static bk_lexer_marks marks;
    const uint32_t language = colours_language(languages, "typescript");
    for (uint32_t index = 0; index < sizeof(cases) / sizeof(cases[0]); index += 1) {
        const uint32_t state = bk_lexer_start(&lexer, language);
        bk_lexer_line_cut cut = cut_of(state, cases[index].text, 1);
        TEST_CHECK(bk_lexer_marks_open(&lexer, &cut, &marks));
        const uint32_t at = cases[index].at;
        TEST_CHECK(bk_lexer_line_keeps(&lexer, &cut, &marks, at, at + 1U) == cases[index].keeps);
    }
}

// The first cut makes a rule look for the `]` of a pattern through all of the line. The second one
// is far from there, and with it the pattern has an end.
static void a_cut_far_from_what_looked_there(void) {
    lexer_open();
    static bk_lexer_marks marks;
    const uint32_t language = colours_language(languages, "typescript");
    const uint32_t state = bk_lexer_start(&lexer, language);
    bk_lexer_line_cut cut = cut_of(state, "x = /[\\(]/ \"/\"", 1);
    uint32_t size = cut.size_bytes;
    for (; size < 300U; size += 1) text[size] = size % 4U == 0 ? ' ' : 'y';
    text[size++] = ']';
    text[size++] = '/';
    text[size++] = '(';
    text[size++] = ';';
    cut.size_bytes = size;
    TEST_CHECK(bk_lexer_marks_open(&lexer, &cut, &marks));
    TEST_CHECK(bk_lexer_line_keeps(&lexer, &cut, &marks, 7, 8));
    TEST_CHECK(!bk_lexer_line_keeps(&lexer, &cut, &marks, size - 3U, size - 2U));
}

// A rule that leaves letters could go back to the ones before the cut, so those lines are read.
static void a_language_that_goes_back_is_read_again(void) {
    lexer_open();
    static bk_lexer_marks marks;
    const uint32_t language = colours_language(languages, "typescript");
    const uint32_t state = bk_lexer_start(&lexer, language);
    const bk_lexer_line_cut cut = cut_of(state, "f(x) ", 20);
    TEST_CHECK(!languages->languages[language].goes_back);
    TEST_CHECK(bk_lexer_marks_open(&lexer, &cut, &marks));
    languages->languages[language].goes_back = true;
    TEST_CHECK(!bk_lexer_marks_open(&lexer, &cut, &marks));
    languages->languages[language].goes_back = false;
}

int main(void) {
    static const test_case cases[] = {
        TEST_CASE(a_line_that_is_cut_has_the_colours_of_all_of_it),
        TEST_CASE(every_pair_of_a_line_goes),
        TEST_CASE(a_cut_that_changes_something_is_seen),
        TEST_CASE(a_cut_far_from_what_looked_there),
        TEST_CASE(a_language_that_goes_back_is_read_again),
    };
    const int32_t failed = test_run(cases, sizeof(cases) / sizeof(cases[0]));
    bk_languages_destroy(languages);
    return failed;
}

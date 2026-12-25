#include "rules/lexer.h"

#include "rules/colours.h"
#include "rules/grammar.h"
#include "rules/names.h"
#include "test.h"
#include "text/app.h"

#include <stdint.h>
#include <string.h>

static app_memory memory;
static bk_languages *languages;
static bk_lexer lexer;

static void lexer_open(uint32_t stacks_max, uint32_t lines_max) {
    if (languages == NULL) languages = colours_languages(&memory);
    bk_lexer_limits limits = bk_lexer_limits_usual();
    limits.stacks_max = stacks_max;
    limits.lines_max = lines_max;
    colours_lexer(languages, &limits, 0, &lexer);
}

static bk_name name_of(const char *text) {
    return (bk_name){.text = (const uint8_t *)text, .size = (uint32_t)strlen(text)};
}

static void the_same_state_has_the_same_number(void) {
    lexer_open(100, 100);
    const uint32_t language = colours_language(languages, "cpp");
    const uint32_t start = bk_lexer_start(&lexer, language);
    TEST_CHECK(bk_lexer_start(&lexer, language) == start);
    const uint32_t first = lexer.lines[start].stack;
    const uint32_t raw = bk_lexer_name_add(&lexer, name_of("raw.END"));
    const uint32_t comment = bk_lexer_name_add(&lexer, name_of("comment"));
    TEST_CHECK(raw >= lexer.names.id_first);
    TEST_CHECK(comment < lexer.names.id_first);
    const uint32_t inside = bk_lexer_stack(&lexer, language, first, raw);
    TEST_CHECK(inside != first);
    TEST_CHECK(bk_lexer_stack(&lexer, language, first, raw) == inside);
    TEST_CHECK(bk_lexer_stack(&lexer, language, first, comment) != inside);
    TEST_CHECK(lexer.stacks[inside].depth == 2);
    // `raw.END` has the rules of `raw`.
    const bk_state *state = &languages->languages[language].states[lexer.stacks[inside].state];
    TEST_CHECK(state->name == bk_lexer_name_find(&lexer, name_of("raw")));
    const uint32_t nothing = bk_lexer_name_add(&lexer, name_of("nothing.like.that"));
    TEST_CHECK(bk_lexer_stack(&lexer, language, first, nothing) == BK_LEXER_NONE);
    TEST_CHECK(!lexer.is_full);
}

// When it is full, what nobody uses goes away, and the rest keeps its number.
static void there_is_room_again(void) {
    lexer_open(8, 6);
    const uint32_t language = colours_language(languages, "cpp");
    const uint32_t start = bk_lexer_start(&lexer, language);
    const uint32_t first = lexer.lines[start].stack;
    uint32_t kept = BK_LEXER_NONE;
    char name[] = "raw.A";
    for (uint32_t round = 0; round < 60; round += 1) {
        name[4] = (char)('A' + (round % 26U));
        const uint32_t id = bk_lexer_name_add(&lexer, name_of(name));
        const uint32_t stack = bk_lexer_stack(&lexer, language, first, id);
        TEST_CHECK(stack != BK_LEXER_NONE);
        const bk_line_state state = {
            .stack = stack, .embedded = BK_LEXER_NONE, .nested = BK_LEXER_NONE};
        const uint32_t line = bk_lexer_line(&lexer, &state);
        if (round == 3) kept = line;
        if (line == BK_LEXER_NONE || lexer.stacks_table.free_first == BK_LEXER_NONE) {
            TEST_CHECK(lexer.is_full || line != BK_LEXER_NONE);
            bk_lexer_keep_open(&lexer);
            bk_lexer_keep_state(&lexer, start);
            if (kept != BK_LEXER_NONE) bk_lexer_keep_state(&lexer, kept);
            bk_lexer_keep_close(&lexer);
            TEST_CHECK(!lexer.is_full);
            TEST_CHECK(bk_lexer_start(&lexer, language) == start);
            if (line == BK_LEXER_NONE) continue;
        }
        if (kept == BK_LEXER_NONE || round <= 4) continue;
        const bk_name same = bk_lexer_name(&lexer, lexer.stacks[lexer.lines[kept].stack].name);
        TEST_CHECK(same.size == 5);
        TEST_CHECK(memcmp(same.text, "raw.D", 5) == 0);
    }
}

// The number of a name that went away is of nobody, and the ones of the grammars are always there.
static void a_name_that_went_away_is_not_used(void) {
    lexer_open(100, 100);
    const uint32_t word = bk_lexer_name_add(&lexer, name_of("comment"));
    const uint32_t late = bk_lexer_name_add(&lexer, name_of("raw.END"));
    TEST_CHECK(bk_lexer_name_is_used(&lexer, word) && bk_lexer_name_is_used(&lexer, late));
    TEST_CHECK(!bk_lexer_name_is_used(&lexer, late + 1U));
    TEST_CHECK(!bk_lexer_name_is_used(&lexer, BK_NAME_NONE));
    bk_lexer_keep_open(&lexer);
    bk_lexer_keep_close(&lexer);
    TEST_CHECK(bk_lexer_name_is_used(&lexer, word) && !bk_lexer_name_is_used(&lexer, late));
}

static void keep_a_state_that_is_not_there(void) {
    lexer_open(8, 8);
    bk_lexer_keep_open(&lexer);
    bk_lexer_keep_state(&lexer, 0);
}

static void misuse_stops_the_program(void) {
    TEST_CHECK_ASSERTS(keep_a_state_that_is_not_there, "line < lexer->lines_table.count_top");
}

int main(void) {
    static const test_case cases[] = {
        TEST_CASE(the_same_state_has_the_same_number),
        TEST_CASE(there_is_room_again),
        TEST_CASE(a_name_that_went_away_is_not_used),
        TEST_CASE(misuse_stops_the_program),
    };
    return test_run(cases, sizeof(cases) / sizeof(cases[0]));
}

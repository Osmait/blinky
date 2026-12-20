#include "rules/grammar.h"

#include "blinky.h"

#include "base/result.h"
#include "blinky_grammars.h"
#include "rules/colours.h"
#include "rules/lexer.h"
#include "rules/lexer_line.h"
#include "rules/names.h"
#include "test.h"
#include "text/app.h"

#include <stddef.h>
#include <stdint.h>
#include <string.h>

#define NUMBERS_MAX 4096U

static uint32_t find(const bk_languages *languages, const char *name) {
    return bk_languages_find(
        languages, (bk_name){.text = (const uint8_t *)name, .size = (uint32_t)strlen(name)});
}

static void every_grammar_of_monaco_is_good(void) {
    app_memory memory = {.allocations = 0};
    bk_languages *languages = colours_languages(&memory);
    TEST_CHECK(memory.allocations == 2);
    TEST_CHECK(memory.alive == 1);
    const uint32_t script = colours_language(languages, "javascript");
    TEST_CHECK(find(languages, "text/javascript") == script);
    TEST_CHECK(find(languages, "JavaScript") == script);
    TEST_CHECK(find(languages, "c++") == colours_language(languages, "cpp"));
    TEST_CHECK(find(languages, "C") == colours_language(languages, "c"));
    TEST_CHECK(find(languages, "Zig") == colours_language(languages, "zig"));
    TEST_CHECK(find(languages, "nothing") == BK_INDEX_NONE);
    TEST_CHECK(find(languages, "") == BK_INDEX_NONE);
    bk_languages_destroy(languages);
    TEST_CHECK(memory.alive == 0);
}

static void words_are_found(void) {
    app_memory memory = {.allocations = 0};
    const blk_allocator allocator = app_allocator(&memory);
    const blk_grammar *const grammar = blk_grammar_cpp();
    bk_languages *languages = NULL;
    TEST_CHECK(bk_languages_create(&allocator, &grammar, 1, &languages) == BK_OK);
    const bk_language *language = &languages->languages[0];
    uint32_t found = 0;
    const uint32_t keyword = bk_names_find(
        &languages->names, (bk_name){.text = (const uint8_t *)"while", .size = 5});
    for (uint32_t words = 0; words < language->words_count; words += 1) {
        const bk_words *list = &language->words[words];
        for (uint32_t index = 0; index < list->count; index += 1) {
            TEST_CHECK(bk_language_has_word(language, words, language->lists[list->first + index]));
        }
        found += bk_language_has_word(language, words, keyword) ? 1U : 0U;
        TEST_CHECK(!bk_language_has_word(language, words, language->postfix));
    }
    TEST_CHECK(found == 1);
    bk_languages_destroy(languages);
}

static void no_memory_is_an_answer(void) {
    const blk_grammar *const grammar = blk_grammar_ini();
    for (uint32_t fails_at = 1; fails_at <= 2; fails_at += 1) {
        app_memory memory = {.fails_at = fails_at};
        const blk_allocator allocator = app_allocator(&memory);
        bk_languages *languages = NULL;
        TEST_CHECK(bk_languages_create(&allocator, &grammar, 1, &languages) == BK_OUT_OF_MEMORY);
        TEST_CHECK(memory.alive == 0);
    }
}

// Any number may be another one. Then the grammar is refused, or it colours badly, but nothing is
// read where it should not.
static void a_broken_grammar_breaks_nothing(void) {
    const blk_grammar *good = blk_grammar_ini();
    static uint32_t numbers[NUMBERS_MAX];
    TEST_CHECK(good->numbers_count <= NUMBERS_MAX);
    test_random random = {.state = 11};
    uint32_t refused = 0;
    bk_lexer_limits limits = bk_lexer_limits_usual();
    limits.steps_per_line = 10000;
    for (uint32_t round = 0; round < 1500; round += 1) {
        (void)memcpy(numbers, good->numbers, sizeof(uint32_t) * good->numbers_count);
        for (uint32_t count = 1U + (round % 3U); count > 0; count -= 1) {
            const uint32_t at = test_random_next(&random) % good->numbers_count;
            const uint32_t any = test_random_next(&random);
            numbers[at] = any % 4U == 0 ? any : any % 40U;
        }
        blk_grammar broken = *good;
        broken.numbers = numbers;
        broken.numbers_count -= round % 50U == 0 ? 1U : 0U;
        const blk_grammar *const grammar = &broken;
        app_memory memory = {.allocations = 0};
        const blk_allocator allocator = app_allocator(&memory);
        bk_languages *languages = NULL;
        if (bk_languages_create(&allocator, &grammar, 1, &languages) != BK_OK) {
            refused += 1;
            TEST_CHECK(memory.alive == 0);
            continue;
        }
        bk_lexer lexer;
        colours_lexer(languages, &limits, 0, &lexer);
        const uint32_t start = bk_lexer_start(&lexer, 0);
        static const char line[] = "[a.b] c = \"d\\n\" # 12.5";
        blk_token tokens[8];
        bk_line_colours colours = {.tokens = tokens, .tokens_max = 8};
        if (start != BK_LEXER_NONE) {
            bk_lexer_colour(&lexer, 0, start,
                &(bk_line_text){.text = (const uint8_t *)line, .size_bytes = sizeof(line) - 1U},
                &colours);
            TEST_CHECK(colours.tokens_count <= 8);
        }
        bk_languages_destroy(languages);
        TEST_CHECK(memory.alive == 0);
    }
    TEST_CHECK(refused > 300);
    TEST_CHECK(refused < 1400);
}

static void destroy_nothing(void) {
    bk_languages_destroy(NULL);
}

static void misuse_stops_the_program(void) {
    TEST_CHECK_ASSERTS(destroy_nothing, "languages != NULL");
}

int main(void) {
    static const test_case cases[] = {
        TEST_CASE(every_grammar_of_monaco_is_good),
        TEST_CASE(words_are_found),
        TEST_CASE(no_memory_is_an_answer),
        TEST_CASE(a_broken_grammar_breaks_nothing),
        TEST_CASE(misuse_stops_the_program),
    };
    return test_run(cases, sizeof(cases) / sizeof(cases[0]));
}

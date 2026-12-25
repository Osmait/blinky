#include "rules/grammar.h"

#include "blinky.h"

#include "base/result.h"
#include "blinky_grammars.h"
#include "rules/colours.h"
#include "rules/grammar_data.h"
#include "rules/language.h"
#include "rules/lexer.h"
#include "rules/lexer_line.h"
#include "rules/names.h"
#include "test.h"
#include "text/app.h"

#include <stddef.h>
#include <stdint.h>
#include <string.h>

#define NUMBERS_MAX 32768U
#define STATES_MANY 4096U
#define RULES_MANY 8192U

// Data that a test changes, and where its tables are.
static uint32_t changed_numbers[NUMBERS_MAX];
static bk_grammar_data changed_data;

static blk_grammar changed_open(const blk_grammar *good) {
    static uint32_t starts[BK_GRAMMAR_STRINGS_MAX];
    static uint32_t sizes[BK_GRAMMAR_STRINGS_MAX];
    TEST_CHECK(good->numbers_count <= NUMBERS_MAX);
    (void)memcpy(changed_numbers, good->numbers, sizeof(uint32_t) * good->numbers_count);
    blk_grammar changed = *good;
    changed.numbers = changed_numbers;
    changed_data = (bk_grammar_data){.starts = starts, .sizes = sizes};
    TEST_CHECK(bk_grammar_open(&changed_data, &changed) == BK_OK);
    return changed;
}

// One of the numbers of a table.
static uint32_t *changed_at(bk_grammar_table table, uint32_t row, uint32_t number) {
    TEST_CHECK(row < changed_data.head.counts[table] && number < bk_grammar_width(table));
    const uint32_t *place = &changed_data.tables[table][(row * bk_grammar_width(table)) + number];
    return &changed_numbers[place - changed_numbers];
}

// With some grammars. The last one is the one that was changed.
static bk_result made_of(
    const blk_grammar *const *grammars, uint32_t count, bk_languages **languages) {
    static app_memory memory;
    memory = (app_memory){.allocations = 0};
    const blk_allocator allocator = app_allocator(&memory);
    const bk_result result = bk_languages_create(&allocator, grammars, count, languages);
    TEST_CHECK(memory.alive == (result == BK_OK ? 1U : 0U));
    return result;
}

// After another one, so that no name has the number that it has in the data.
static bk_result made_with(const blk_grammar *grammar, bk_languages **languages) {
    const blk_grammar *const grammars[] = {blk_grammar_json(), grammar};
    return made_of(grammars, 2, languages);
}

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

// The first action of groups, whose list has places of actions.
static uint32_t groups_first(void) {
    for (uint32_t row = 0; row < changed_data.head.counts[BK_TABLE_ACTIONS]; row += 1) {
        if (*changed_at(BK_TABLE_ACTIONS, row, 0) == BK_ACTION_GROUPS) return row;
    }
    TEST_CHECK(false);
    return 0;
}

static void a_list_is_of_words_or_of_actions(void) {
    const blk_grammar broken = changed_open(blk_grammar_cpp());
    const uint32_t groups = groups_first();
    const uint32_t count = *changed_at(BK_TABLE_ACTIONS, groups, 2);
    const uint32_t first = *changed_at(BK_TABLE_ACTIONS, groups, 1);
    TEST_CHECK(count > 0);
    bk_languages *languages = NULL;
    // They share one number, and then none.
    *changed_at(BK_TABLE_WORDS, 0, 0) = first + count - 1U;
    *changed_at(BK_TABLE_WORDS, 0, 1) = 1;
    TEST_CHECK(made_with(&broken, &languages) == BK_INVALID);
    *changed_at(BK_TABLE_WORDS, 0, 1) = 0;
    TEST_CHECK(made_with(&broken, &languages) == BK_OK);
    bk_languages_destroy(languages);
}

static void the_start_is_one_of_the_states(void) {
    const blk_grammar broken = changed_open(blk_grammar_ini());
    // The place of `start` in the head. The name of the language is no state.
    const uint32_t at = (uint32_t)(offsetof(bk_grammar_head, start) / sizeof(uint32_t));
    TEST_CHECK(changed_numbers[at] == changed_data.head.start);
    changed_numbers[at] = changed_data.head.name;
    bk_languages *languages = NULL;
    TEST_CHECK(made_with(&broken, &languages) == BK_INVALID);
}

// All the states have all the rules, and 32 bits may not count their lists.
static void many_states_with_many_rules_are_refused(void) {
    static uint32_t numbers[NUMBERS_MAX + (STATES_MANY * 3U) + (RULES_MANY * 4U)];
    const blk_grammar good = changed_open(blk_grammar_ini());
    const uint32_t *old = changed_data.head.counts;
    const uint32_t states_at = (uint32_t)(changed_data.tables[BK_TABLE_STATES] - changed_numbers);
    const uint32_t after = states_at + (old[BK_TABLE_STATES] * 3U) + (old[BK_TABLE_RULES] * 4U);
    (void)memcpy(numbers, changed_numbers, sizeof(uint32_t) * states_at);
    numbers[(offsetof(bk_grammar_head, counts) / sizeof(uint32_t)) + BK_TABLE_STATES] = STATES_MANY;
    numbers[(offsetof(bk_grammar_head, counts) / sizeof(uint32_t)) + BK_TABLE_RULES] = RULES_MANY;
    uint32_t at = states_at;
    for (uint32_t state = 0; state < STATES_MANY; state += 1) {
        numbers[at] = changed_data.head.start;
        numbers[at + 1U] = 0;
        numbers[at + 2U] = RULES_MANY;
        at += 3U;
    }
    for (uint32_t rule = 0; rule < RULES_MANY; rule += 1) {
        for (uint32_t number = 0; number < 4U; number += 1) {
            numbers[at + number] = *changed_at(BK_TABLE_RULES, 0, number);
        }
        at += 4U;
    }
    (void)memcpy(&numbers[at], &changed_numbers[after],
        sizeof(uint32_t) * (size_t)(good.numbers_count - after));
    blk_grammar broken = good;
    broken.numbers = numbers;
    broken.numbers_count = at + good.numbers_count - after;
    bk_languages *languages = NULL;
    TEST_CHECK(made_with(&broken, &languages) == BK_INVALID);
}

// Data with one text more, which nobody uses and has so many bytes that are not there: only who
// copies the texts would read them, and there is no memory for that.
static blk_grammar long_open(const blk_grammar *good, uint32_t more_bytes) {
    static uint32_t numbers[NUMBERS_MAX + 1U];
    const blk_grammar short_one = changed_open(good);
    const uint32_t texts = changed_data.head.strings_count;
    const uint32_t end = (uint32_t)(sizeof(bk_grammar_head) / sizeof(uint32_t)) + texts;
    (void)memcpy(numbers, changed_numbers, sizeof(uint32_t) * end);
    numbers[offsetof(bk_grammar_head, strings_count) / sizeof(uint32_t)] = texts + 1U;
    numbers[end] = more_bytes;
    (void)memcpy(&numbers[end + 1U], &changed_numbers[end],
        sizeof(uint32_t) * (size_t)(short_one.numbers_count - end));
    blk_grammar changed = short_one;
    changed.numbers = numbers;
    changed.numbers_count += 1U;
    changed.text_bytes += more_bytes;
    return changed;
}

// What so many of the same grammar answer when there is only memory to work.
static bk_result long_made(const blk_grammar *grammar, uint32_t count) {
    static const blk_grammar *grammars[BK_LANGUAGES_MAX];
    app_memory memory = {.fails_at = 2};
    const blk_allocator allocator = app_allocator(&memory);
    bk_languages *languages = NULL;
    for (uint32_t index = 0; index < count; index += 1) grammars[index] = grammar;
    const bk_result result = bk_languages_create(&allocator, grammars, count, &languages);
    TEST_CHECK(memory.alive == 0);
    TEST_CHECK(memory.allocations == (result == BK_OUT_OF_MEMORY ? 2U : 1U));
    return result;
}

// Each text takes its letters and what goes before them, and all the grammars together have less
// than a fourth of what 32 bits count.
static void too_many_letters_are_refused(void) {
    const blk_grammar *const good = blk_grammar_ini();
    (void)changed_open(good);
    const uint32_t heads = (changed_data.head.strings_count + 2U) * BK_NAME_HEAD_BYTES;
    const uint32_t most = (UINT32_MAX / 4U) - heads - (uint32_t)good->text_bytes;
    blk_grammar changed = long_open(good, most);
    TEST_CHECK(long_made(&changed, 1) == BK_OUT_OF_MEMORY);
    TEST_CHECK(long_made(&changed, 2) == BK_LIMIT_REACHED);
    changed = long_open(good, most + 1U);
    TEST_CHECK(long_made(&changed, 1) == BK_LIMIT_REACHED);
    // The letters alone fit, and the next ones would go around.
    changed = long_open(good, most + heads - BK_NAME_HEAD_BYTES);
    TEST_CHECK(long_made(&changed, 1) == BK_LIMIT_REACHED);
    TEST_CHECK(long_made(&changed, 5) == BK_LIMIT_REACHED);
    TEST_CHECK(long_made(&changed, BK_LANGUAGES_MAX) == BK_LIMIT_REACHED);
}

static void enter_ask(const bk_languages *languages, const char *before, const char *after) {
    bk_lexer lexer;
    const bk_lexer_limits limits = bk_lexer_limits_usual();
    colours_lexer(languages, &limits, 1, &lexer);
    const uint32_t language = languages->count - 1U;
    const bk_enter_text text = {
        .before = {.text = (const uint8_t *)before, .size = (uint32_t)strlen(before)},
        .after = {.text = (const uint8_t *)after, .size = (uint32_t)strlen(after)}};
    bk_enter enter;
    if (!bk_language_enter(languages, language, &lexer.room, &text, BK_LEVEL_FULL, &enter)) return;
    TEST_CHECK(bk_names_at(&languages->names, enter.append).size < 100);
}

// The empty text is a letter now. Another grammar would bring its own.
static void a_grammar_without_the_empty_text_works(void) {
    blk_grammar changed = changed_open(blk_grammar_cpp());
    static uint8_t text[1U << 16U];
    TEST_CHECK(changed.text_bytes < sizeof(text));
    const uint32_t sizes = (uint32_t)(sizeof(bk_grammar_head) / sizeof(uint32_t));
    uint32_t empty = 0;
    while (changed_numbers[sizes + empty] != 0) empty += 1U;
    TEST_CHECK(empty < changed_data.head.strings_count);
    const uint32_t start = changed_data.starts[empty];
    (void)memcpy(text, changed.text, start);
    text[start] = '~';
    (void)memcpy(&text[start + 1U], &changed.text[start], (size_t)changed.text_bytes - start);
    changed.text = text;
    changed.text_bytes += 1U;
    changed_numbers[sizes + empty] = 1;
    bk_languages *languages = NULL;
    const blk_grammar *const alone = &changed;
    TEST_CHECK(made_of(&alone, 1, &languages) == BK_OK);
    enter_ask(languages, "a {", "}");
    bk_languages_destroy(languages);
}

// The lists of the groups are as in the data, whatever was done with the ones of words.
static void groups_check(const bk_languages *languages) {
    const bk_language *language = &languages->languages[1];
    for (uint32_t index = 0; index < language->actions_count; index += 1) {
        const bk_action *action = &language->actions[index];
        if (action->kind != BK_ACTION_GROUPS) continue;
        for (uint32_t group = 0; group < action->token; group += 1) {
            const uint32_t place = action->token_kind + group;
            TEST_CHECK(language->lists[place] == *changed_at(BK_TABLE_LISTS, place, 0));
        }
    }
}

// The numbers that say where a list, a state or a rule is, of a grammar that has all of them.
static void the_places_may_be_any(void) {
    test_random random = {.state = 47};
    uint32_t refused = 0;
    for (uint32_t round = 0; round < 600; round += 1) {
        const blk_grammar broken = changed_open(blk_grammar_cpp());
        const uint32_t *counts = changed_data.head.counts;
        const uint32_t any = test_random_next(&random);
        const uint32_t list = any % counts[BK_TABLE_LISTS];
        const uint32_t words = test_random_next(&random) % counts[BK_TABLE_WORDS];
        const uint32_t state = test_random_next(&random) % counts[BK_TABLE_STATES];
        const uint32_t few = test_random_next(&random) % 8U;
        const uint32_t start_at = (uint32_t)(offsetof(bk_grammar_head, start) / sizeof(uint32_t));
        if (round % 4U == 0) {
            *changed_at(BK_TABLE_WORDS, words, 0) = list;
            *changed_at(BK_TABLE_WORDS, words, 1) = few;
        } else if (round % 4U == 1U) {
            *changed_at(BK_TABLE_ACTIONS, groups_first(), 1) = list;
        } else if (round % 4U == 2U) {
            *changed_at(BK_TABLE_STATES, state, 1) = any % counts[BK_TABLE_RULES];
            *changed_at(BK_TABLE_STATES, state, 2) = few;
        } else {
            changed_numbers[start_at] = any % changed_data.head.strings_count;
        }
        bk_languages *languages = NULL;
        if (made_with(&broken, &languages) != BK_OK) {
            refused += 1;
            continue;
        }
        groups_check(languages);
        bk_lexer lexer;
        const bk_lexer_limits limits = bk_lexer_limits_usual();
        colours_lexer(languages, &limits, 1, &lexer);
        const uint32_t start = bk_lexer_start(&lexer, 1);
        TEST_CHECK(start != BK_LEXER_NONE);
        static const char line[] = "#include <a.h> // b";
        blk_token tokens[16];
        bk_line_colours colours = {.tokens = tokens, .tokens_max = 16};
        bk_lexer_colour(&lexer, 1, start,
            &(bk_line_text){.text = (const uint8_t *)line, .size_bytes = sizeof(line) - 1U},
            &colours);
        TEST_CHECK(colours.tokens_count <= 16);
        enter_ask(languages, "if (a) {", "}");
        bk_languages_destroy(languages);
    }
    TEST_CHECK(refused > 100);
    TEST_CHECK(refused < 500);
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
        TEST_CASE(a_list_is_of_words_or_of_actions),
        TEST_CASE(the_start_is_one_of_the_states),
        TEST_CASE(many_states_with_many_rules_are_refused),
        TEST_CASE(too_many_letters_are_refused),
        TEST_CASE(a_grammar_without_the_empty_text_works),
        TEST_CASE(the_places_may_be_any),
        TEST_CASE(misuse_stops_the_program),
    };
    return test_run(cases, sizeof(cases) / sizeof(cases[0]));
}

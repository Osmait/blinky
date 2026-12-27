// Plays what `oracle/monarch.mjs` recorded: small grammars, some of the tests of VS Code and others
// made by chance, and the colours that Monarch gave with each one.
#include "blinky.h"

#include "base/result.h"
#include "json.h"
#include "parity/grammar_record.h"
#include "rules/colours.h"
#include "rules/grammar.h"
#include "rules/lexer.h"
#include "rules/lexer_line.h"
#include "rules/names.h"
#include "test.h"
#include "text/app.h"

#include <stdbool.h>
#include <stddef.h>
#include <stdint.h>
#include <stdio.h>
#include <stdlib.h>
#include <string.h>

#define RECORD_BYTES_MAX (1U << 20U)
#define NODES_MAX (1U << 17U)
#define TOKENS_MAX 256U
// A grammar that never ends in Monaco ends here soon.
#define STEPS_PER_LINE 100000U

static char record_text[RECORD_BYTES_MAX];
static json_node nodes[NODES_MAX];
static uint32_t back_count; // Grammars that go back in a line.

static bool text_is(const json *record, uint32_t list, uint32_t index, bk_name name) {
    char text[512];
    const uint32_t size = json_text(record, json_item(record, list, index), text, sizeof(text));
    return size == name.size && memcmp(text, name.text, size) == 0;
}

static bool tokens_are(
    const json *record, uint32_t expected, const bk_lexer *lexer, const bk_line_colours *colours) {
    const uint32_t types = json_member(record, 0, "types");
    const uint32_t names = json_member(record, 0, "languages");
    if (record->nodes[expected].count != 3U * colours->tokens_count) return false;
    for (uint32_t index = 0; index < colours->tokens_count; index += 1) {
        int64_t numbers[3] = {0};
        for (uint32_t each = 0; each < 3; each += 1) {
            const uint32_t node = json_item(record, expected, (3U * index) + each);
            TEST_CHECK(json_integer(record, node, &numbers[each]));
        }
        const blk_token *token = &colours->tokens[index];
        const bool is_unknown = (token->language & BK_LANGUAGE_UNKNOWN) != 0;
        const uint32_t name = is_unknown ? token->language & ~BK_LANGUAGE_UNKNOWN
                                         : lexer->languages->languages[token->language].name;
        if (token->start != numbers[0]) return false;
        if (!text_is(record, types, (uint32_t)numbers[1], bk_lexer_name(lexer, token->type))) {
            return false;
        }
        if (!text_is(record, names, (uint32_t)numbers[2], bk_lexer_name(lexer, name))) {
            return false;
        }
    }
    return true;
}

// Answers the line where it is different, or how many lines there are.
static uint32_t lines_play(const json *record, bk_lexer *lexer) {
    static blk_token tokens[TOKENS_MAX];
    static char text[4096];
    const uint32_t lines = json_member(record, 0, "lines");
    const uint32_t count = record->nodes[lines].count;
    uint32_t state = bk_lexer_start(lexer, 0);
    test_random random = {.state = 515};
    if (state == BK_LEXER_NONE) return 0;
    uint32_t line = lines + 1U;
    uint32_t expected = json_member(record, 0, "tokens") + 1U;
    for (uint32_t index = 0; index < count; index += 1) {
        const uint32_t size = json_text(record, line, text, sizeof(text));
        TEST_CHECK(size <= sizeof(text));
        bk_line_colours colours = {.tokens = tokens, .tokens_max = TOKENS_MAX};
        bk_lexer_colour(lexer, 0, state,
            &(bk_line_text){.text = (const uint8_t *)text, .size_bytes = size, .has_newline = true},
            &colours);
        if (!tokens_are(record, expected, lexer, &colours)) return index;
        const bk_line_text whole = {
            .text = (const uint8_t *)text, .size_bytes = size, .has_newline = true};
        (void)colours_cuts_check(lexer, state, &whole, &random);
        state = colours.state;
        line = record->nodes[line].next;
        expected = record->nodes[expected].next;
    }
    return count;
}

// Whether the language knows if some of its rules leave letters that they matched.
static bool goes_back_check(const bk_language *language) {
    bool goes_back = false;
    for (uint32_t index = 0; index < language->actions_count; index += 1) {
        const bk_action *action = &language->actions[index];
        goes_back = goes_back || (action->kind == BK_ACTION_FULL && action->go_back > 0);
    }
    TEST_CHECK(language->goes_back == goes_back);
    return goes_back;
}

static bool record_play(const json *record) {
    blk_grammar grammars[GRAMMAR_RECORDS];
    const blk_grammar *pointers[GRAMMAR_RECORDS] = {&grammars[0], &grammars[1]};
    const uint32_t list = json_member(record, 0, "grammars");
    const uint32_t count = record->nodes[list].count;
    TEST_CHECK(count <= GRAMMAR_RECORDS);
    for (uint32_t index = 0; index < count; index += 1) {
        grammar_record_read(record, json_item(record, list, index), index, &grammars[index]);
    }
    app_memory memory = {.allocations = 0};
    const blk_allocator allocator = app_allocator(&memory);
    bk_languages *languages = NULL;
    TEST_CHECK(bk_languages_create(&allocator, pointers, count, &languages) == BK_OK);
    for (uint32_t index = 0; index < count; index += 1) {
        if (goes_back_check(&languages->languages[index])) back_count += 1;
    }
    bk_lexer_limits limits = bk_lexer_limits_usual();
    int64_t units = 0;
    TEST_CHECK(json_integer(record, json_member(record, 0, "limit"), &units));
    limits.line_units = (uint32_t)units;
    limits.steps_per_line = STEPS_PER_LINE;
    static bk_lexer lexer;
    colours_lexer(languages, &limits, 0, &lexer);
    const uint32_t lines = record->nodes[json_member(record, 0, "lines")].count;
    const uint32_t played = lines_play(record, &lexer);
    bk_languages_destroy(languages);
    TEST_CHECK(memory.alive == 0);
    if (played == lines) return true;
    char title[128] = "";
    (void)json_text(record, json_member(record, 0, "title"), title, sizeof(title) - 1U);
    (void)fprintf(stderr, "%s: line %u is different\n", title, played + 1U);
    return false;
}

static uint32_t file_play(const char *path) {
    FILE *file = fopen(path, "r");
    TEST_CHECK(file != NULL);
    uint32_t bad = 0;
    uint32_t count = 0;
    while (fgets(record_text, sizeof(record_text), file) != NULL) {
        json record = {.text = record_text,
            .text_bytes = (uint32_t)strlen(record_text),
            .nodes = nodes,
            .nodes_max = NODES_MAX};
        TEST_CHECK(json_parse(&record));
        bad += record_play(&record) ? 0U : 1U;
        count += 1;
    }
    TEST_CHECK(fclose(file) == 0);
    (void)printf("%u grammars, %u different\n", (unsigned)count, (unsigned)bad);
    return bad;
}

static void every_grammar_colours_as_in_monaco(void) {
    TEST_CHECK(file_play(TEST_PARITY_FOLDER "/recorded/monarch.jsonl") == 0);
    TEST_CHECK(back_count > 0);
}

// With files, only those.
int main(int argc, char **argv) {
    uint32_t bad = 0;
    for (int32_t index = 1; index < argc; index += 1) bad += file_play(argv[index]);
    if (argc > 1) return bad == 0 ? EXIT_SUCCESS : EXIT_FAILURE;
    static const test_case cases[] = {
        TEST_CASE(every_grammar_colours_as_in_monaco),
    };
    return test_run(cases, sizeof(cases) / sizeof(cases[0]));
}

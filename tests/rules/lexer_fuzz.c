// Any text in any language: the colours are in order, they are the same twice, also after
// forgetting what nobody uses, a cut that changes no colour is one, and the rules of the language
// say places that are in the line.
#include "blinky.h"

#include "rules/colours.h"
#include "rules/grammar.h"
#include "rules/language.h"
#include "rules/lexer.h"
#include "rules/lexer_line.h"
#include "rules/names.h"
#include "test.h"
#include "text/app.h"

#include "base/utf8.h"
#include "rules/pattern_match.h"

#include <stdbool.h>
#include <stddef.h>
#include <stdint.h>
#include <string.h>

#define TOKENS_MAX 2048U

static bk_languages *languages;
static bk_lexer lexers[2]; // One of them forgets.

// libFuzzer calls it from another file, so it cannot be static.
// NOLINTNEXTLINE(misc-use-internal-linkage)
int LLVMFuzzerTestOneInput(const uint8_t *data, size_t size_bytes);

static void lexers_open(void) {
    static app_memory memory;
    languages = colours_languages(&memory);
    bk_lexer_limits limits = bk_lexer_limits_usual();
    limits.steps_per_line = 200000;
    colours_lexer(languages, &limits, 0, &lexers[0]);
    limits.stacks_max = 64;
    limits.lines_max = 16;
    limits.names_max = 64;
    limits.names_bytes_max = 4096;
    colours_lexer(languages, &limits, 1, &lexers[1]);
}

static void forget(bk_lexer *lexer, uint32_t state) {
    bk_lexer_keep_open(lexer);
    bk_lexer_keep_state(lexer, state);
    bk_lexer_keep_close(lexer);
}

static void colours_check(const bk_line_text *line, const bk_line_colours *colours) {
    TEST_CHECK(colours->tokens_count <= colours->tokens_max);
    for (uint32_t index = 0; index < colours->tokens_count; index += 1) {
        const blk_token *token = &colours->tokens[index];
        TEST_CHECK(token->start <= line->size_bytes);
        TEST_CHECK(index == 0 || token->start > colours->tokens[index - 1U].start);
        TEST_CHECK(token->start == line->size_bytes || !bk_utf8_is_tail(line->text[token->start]));
    }
}

static void same_check(const bk_line_colours colours[2]) {
    TEST_CHECK(colours[0].outcome == colours[1].outcome);
    TEST_CHECK(colours[0].tokens_count == colours[1].tokens_count);
    for (uint32_t index = 0; index < colours[0].tokens_count; index += 1) {
        const blk_token *first = &colours[0].tokens[index];
        const blk_token *second = &colours[1].tokens[index];
        TEST_CHECK(first->start == second->start);
        const bk_name type = bk_lexer_name(&lexers[0], first->type);
        const bk_name other = bk_lexer_name(&lexers[1], second->type);
        TEST_CHECK(type.size == other.size);
        TEST_CHECK(type.size == 0 || memcmp(type.text, other.text, type.size) == 0);
    }
}

static void rules_check(uint32_t language, const bk_line_text *line) {
    const bk_language *about = &languages->languages[language];
    bk_pattern_room *room = &lexers[0].room;
    const bk_name text = {.text = line->text, .size = line->size_bytes};
    uint32_t middle = text.size / 2U;
    while (middle > 0 && middle < text.size && bk_utf8_is_tail(text.text[middle])) middle -= 1;
    bk_word word;
    if (bk_language_word(about, room, text, middle, &word)) {
        TEST_CHECK(word.start <= middle);
        TEST_CHECK(word.end >= middle);
        TEST_CHECK(word.end <= text.size);
    }
    (void)bk_language_indent(about, room, text);
    const bk_enter_text enter_text = {.previous = text,
        .before = {.text = text.text, .size = middle},
        .after = {.text = &text.text[middle], .size = text.size - middle}};
    bk_enter enter;
    (void)bk_language_enter(languages, language, room, &enter_text, BK_LEVEL_FULL, &enter);
    (void)bk_languages_of_file(languages, room, text, text);
}

int LLVMFuzzerTestOneInput(const uint8_t *data, size_t size_bytes) {
    static blk_token tokens[2][TOKENS_MAX];
    if (languages == NULL) lexers_open();
    if (size_bytes < 1 || !bk_utf8_is_valid(&data[1], size_bytes - 1U)) return 0;
    const uint32_t language = data[0] % languages->count;
    uint32_t states[2];
    for (uint32_t which = 0; which < 2; which += 1) {
        // The text before may have left no room.
        bk_lexer_keep_open(&lexers[which]);
        bk_lexer_keep_close(&lexers[which]);
        states[which] = bk_lexer_start(&lexers[which], language);
        TEST_CHECK(states[which] != BK_LEXER_NONE);
        forget(&lexers[which], states[which]);
    }
    size_t at = 1;
    while (at <= size_bytes) {
        const uint8_t *start = &data[at];
        const uint32_t length = (uint32_t)bk_utf8_find_byte(start, size_bytes - at, '\n');
        const bk_line_text line = {
            .text = start, .size_bytes = length, .has_newline = at + length < size_bytes};
        bk_line_colours colours[2];
        for (uint32_t which = 0; which < 2; which += 1) {
            colours[which] = (bk_line_colours){.tokens = tokens[which], .tokens_max = TOKENS_MAX};
            bk_lexer_colour(&lexers[which], language, states[which], &line, &colours[which]);
            colours_check(&line, &colours[which]);
        }
        const bool is_full = colours[0].outcome == BK_LINE_FULL ||
                             colours[1].outcome == BK_LINE_FULL;
        if (is_full) return 0;
        same_check(colours);
        colours_columns_check(&lexers[0], states[0], &line, &colours[0]);
        rules_check(language, &line);
        test_random random = {.state = data[0] + at};
        (void)colours_cuts_check(&lexers[0], states[0], &line, &random);
        states[0] = colours[0].state;
        states[1] = colours[1].state;
        forget(&lexers[1], states[1]);
        at += length + 1U;
    }
    return 0;
}

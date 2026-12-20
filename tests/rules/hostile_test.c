// Lines that nobody writes by hand, in every language: each one ends, inside its limit of steps,
// with good tokens or without any.
#include "rules/colours.h"
#include "rules/grammar.h"
#include "rules/lexer.h"
#include "rules/lexer_line.h"
#include "rules/names.h"
#include "test.h"
#include "text/app.h"

#include <stdint.h>
#include <stdio.h>
#include <stdlib.h>
#include <string.h>

#define TOKENS_MAX (BK_LINE_UNITS_MAX + 1U)
#define TURNS 2U
// The longest line is too much for every commit. `hostile_test 19999` plays it in a minute.
#define SIZE_USUAL 120U
#define STEPS_USUAL 10000U

// What each line repeats: what opens and never closes, and what makes a pattern try many ways.
static const char *const pieces[] = {"a", " ", "\t", "0", "(", ")", "[", "{", "}", "<", ">", "\"",
    "'", "`", "/", "\\", "*", "_", "-", "#", "&", ".", ",", "@", "$", "|", "=", "!", "\xC3\xA9",
    "/*", "//", "*/", "<!--", "--", "${", "a ", "a.", "a(", "(a", "\\\"", "\"\"", "\"a", "R\"(",
    "r#\"", "<a ", "</", "a=", "0.", "0x", "1e", "{{", "[[", "](", "**", "__", "*a", "~~~", "```",
    "#{", "@@", "\\\\", "<?", "%>", "::", "a::", "a b", " a=\"", "<a>", "*a* ", "[a](", "'a'",
    "/a"};

static const char *const ends[] = {"", "!", "\"", "*/"};

static app_memory memory;

typedef struct counts {
    uint32_t lines;
    uint32_t slow;
    uint32_t steps_most;
} counts;

static void colours_are_good(const bk_line_colours *colours, uint32_t size) {
    TEST_CHECK(colours->outcome == BK_LINE_GOOD || colours->outcome == BK_LINE_SLOW ||
               colours->outcome == BK_LINE_WRONG);
    TEST_CHECK(!colours->is_cut);
    TEST_CHECK(colours->tokens_count <= size);
    for (uint32_t index = 0; index < colours->tokens_count; index += 1) {
        TEST_CHECK(colours->tokens[index].start < size);
        if (index > 0)
            TEST_CHECK(colours->tokens[index].start >= colours->tokens[index - 1U].start);
    }
}

// The same line a few times, each one from the state where the last one ended.
static void line_play(
    bk_lexer *lexer, uint32_t language, const uint8_t *text, uint32_t size, counts *all) {
    static blk_token tokens[TOKENS_MAX];
    uint32_t state = bk_lexer_start(lexer, language);
    TEST_CHECK(state != BK_LEXER_NONE);
    for (uint32_t turn = 0; turn < TURNS; turn += 1) {
        bk_line_colours colours = {.tokens = tokens, .tokens_max = TOKENS_MAX};
        bk_lexer_colour(lexer, language, state,
            &(bk_line_text){.text = text, .size_bytes = size, .has_newline = true}, &colours);
        colours_are_good(&colours, size);
        const uint64_t steps = lexer->limits.steps_per_line - lexer->room.steps_left;
        TEST_CHECK(steps <= lexer->limits.steps_per_line);
        if (steps > all->steps_most) all->steps_most = (uint32_t)steps;
        all->slow += colours.outcome == BK_LINE_SLOW ? 1U : 0U;
        all->lines += 1;
        state = colours.state;
    }
}

static uint32_t line_write(uint8_t *text, uint32_t size_max, const char *piece, const char *end) {
    const uint32_t piece_size = (uint32_t)strlen(piece);
    const uint32_t end_size = (uint32_t)strlen(end);
    const uint32_t size = size_max - end_size - ((size_max - end_size) % piece_size);
    for (uint32_t at = 0; at < size; at += 1) text[at] = (uint8_t)piece[at % piece_size];
    for (uint32_t at = 0; at < end_size; at += 1) text[size + at] = (uint8_t)end[at];
    return size + end_size;
}

static void language_play(const bk_languages *languages, uint32_t language,
    const bk_lexer_limits *limits, uint32_t size_max) {
    static uint8_t text[BK_LINE_UNITS_MAX];
    static bk_lexer lexer;
    colours_lexer(languages, limits, 0, &lexer);
    counts all = {.lines = 0};
    for (uint32_t piece = 0; piece < sizeof(pieces) / sizeof(pieces[0]); piece += 1) {
        for (uint32_t end = 0; end < sizeof(ends) / sizeof(ends[0]); end += 1) {
            const uint32_t size = line_write(text, size_max, pieces[piece], ends[end]);
            line_play(&lexer, language, text, size, &all);
        }
    }
    const bk_name name = bk_lexer_name(&lexer, languages->languages[language].name);
    (void)printf("%.*s: %u lines, %u over the limit, at most %u steps\n", (int)name.size, name.text,
        all.lines, all.slow, all.steps_most);
}

static void languages_play(const bk_lexer_limits *limits, uint32_t size_max) {
    bk_languages *languages = colours_languages(&memory);
    const uint64_t allocated = memory.allocations;
    for (uint32_t language = 0; language < languages->count; language += 1) {
        language_play(languages, language, limits, size_max);
    }
    TEST_CHECK(memory.allocations == allocated);
    bk_languages_destroy(languages);
    TEST_CHECK(memory.alive == 0);
}

static void every_line_ends(void) {
    bk_lexer_limits limits = bk_lexer_limits_usual();
    limits.steps_per_line = STEPS_USUAL;
    languages_play(&limits, SIZE_USUAL);
}

// With a number, lines of that size and the usual limits.
int main(int argc, char **argv) {
    if (argc > 1) {
        const bk_lexer_limits limits = bk_lexer_limits_usual();
        const unsigned long size = strtoul(argv[1], NULL, 10);
        TEST_CHECK(size > 0 && size < BK_LINE_UNITS_MAX);
        languages_play(&limits, (uint32_t)size);
        return EXIT_SUCCESS;
    }
    static const test_case cases[] = {
        TEST_CASE(every_line_ends),
    };
    return test_run(cases, sizeof(cases) / sizeof(cases[0]));
}

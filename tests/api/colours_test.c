// Only with `blinky.h`, as an app: it finds the language of a file and colours its lines.
#include "blinky.h"

#include "blinky_grammars.h"
#include "test.h"
#include "text/app.h"

#include <stdbool.h>
#include <stddef.h>
#include <stdint.h>
#include <string.h>

#define GRAMMARS_MAX 128U
#define TOKENS_MAX 64U
#define NESTED_DEPTH 12U
#define NESTED_LINES (4U * ((1U << NESTED_DEPTH) - 1U)) // Two for each one, but the first.
#define UNKNOWN_STATE 999999U

static app_memory memory;
static blk_languages *languages;
static blk_lexer *lexer;

static const uint8_t *letters(const char *text) {
    return (const uint8_t *)text;
}

static void languages_open(void) {
    const blk_grammar *grammars[GRAMMARS_MAX];
    const uint32_t count = blk_grammars_all(grammars, GRAMMARS_MAX);
    TEST_CHECK(count <= GRAMMARS_MAX);
    const blk_allocator allocator = app_allocator(&memory);
    TEST_CHECK(blk_languages_create(&allocator, grammars, count, &languages) == BLK_OK);
    TEST_CHECK(blk_lexer_create(&allocator, languages, &lexer) == BLK_OK);
}

static void languages_close(void) {
    blk_lexer_destroy(lexer);
    blk_languages_destroy(languages);
    TEST_CHECK(memory.alive == 0);
}

static uint32_t language_find(const char *name) {
    uint32_t language = 0;
    TEST_CHECK(blk_language_find(languages, letters(name), strlen(name), &language) == BLK_OK);
    return language;
}

static bool name_is(const uint8_t *name, uint64_t name_bytes, const char *expected) {
    return name_bytes == strlen(expected) && memcmp(name, expected, (size_t)name_bytes) == 0;
}

static bool type_is(uint32_t type, const char *expected) {
    const uint8_t *name = NULL;
    uint64_t size = 0;
    TEST_CHECK(blk_lexer_type(lexer, type, &name, &size) == BLK_OK);
    return name_is(name, size, expected);
}

// The line goes on from the one before it, as in a file.
static blk_result line_colour(blk_line_colours *line, const char *text) {
    line->text = letters(text);
    line->text_bytes = strlen(text);
    return blk_lexer_line(lexer, line);
}

static void a_file_gets_its_colours(void) {
    languages_open();
    static const char path[] = "/src/Main.CPP";
    uint32_t language = 0;
    TEST_CHECK(blk_lexer_language_of_file(lexer, letters(path), strlen(path), NULL, 0, &language) ==
               BLK_OK);
    TEST_CHECK(language == language_find("C++"));
    blk_token tokens[TOKENS_MAX];
    blk_line_colours line = {.size = sizeof(line), .tokens = tokens, .tokens_max = TOKENS_MAX};
    TEST_CHECK(blk_lexer_start(lexer, language, &line.state) == BLK_OK);
    const uint32_t start = line.state;
    TEST_CHECK(line_colour(&line, "int a; /* one") == BLK_OK);
    TEST_CHECK(line.outcome == BLK_COLOURS_GOOD);
    TEST_CHECK(type_is(tokens[0].type, "keyword.int.cpp"));
    TEST_CHECK(tokens[line.tokens_count - 1U].start == 7);
    TEST_CHECK(type_is(tokens[line.tokens_count - 1U].type, "comment.cpp"));
    TEST_CHECK(line.state != start);
    const uint32_t inside = line.state;
    TEST_CHECK(line_colour(&line, "two") == BLK_OK);
    TEST_CHECK(line.tokens_count == 1);
    TEST_CHECK(line.state == inside);
    TEST_CHECK(line_colour(&line, "*/") == BLK_OK);
    TEST_CHECK(line.state == start);
    languages_close();
}

static void a_language_inside_of_another(void) {
    languages_open();
    blk_token tokens[TOKENS_MAX];
    blk_line_colours line = {.size = sizeof(line), .tokens = tokens, .tokens_max = TOKENS_MAX};
    TEST_CHECK(blk_lexer_start(lexer, language_find("html"), &line.state) == BLK_OK);
    TEST_CHECK(line_colour(&line, "<style>") == BLK_OK);
    TEST_CHECK(line_colour(&line, "a { color: red }") == BLK_OK);
    const uint8_t *name = NULL;
    uint64_t size = 0;
    TEST_CHECK(blk_language_name(languages, tokens[0].language, &name, &size) == BLK_OK);
    TEST_CHECK(name_is(name, size, "css"));
    // Nobody has the one of this block of Markdown, so its name is a type.
    TEST_CHECK(blk_lexer_start(lexer, language_find("markdown"), &line.state) == BLK_OK);
    TEST_CHECK(line_colour(&line, "```nothing") == BLK_OK);
    TEST_CHECK(line_colour(&line, "a b") == BLK_OK);
    TEST_CHECK((tokens[0].language & BLK_LANGUAGE_UNKNOWN) != 0);
    TEST_CHECK(type_is(tokens[0].language & ~BLK_LANGUAGE_UNKNOWN, "nothing"));
    languages_close();
}

static void a_line_that_is_too_much(void) {
    languages_open();
    static char text[20001];
    (void)memset(text, 'a', sizeof(text) - 1U);
    blk_token tokens[2];
    blk_line_colours line = {.size = sizeof(line), .tokens = tokens, .tokens_max = 2};
    TEST_CHECK(blk_lexer_start(lexer, language_find("c"), &line.state) == BLK_OK);
    const uint32_t start = line.state;
    TEST_CHECK(line_colour(&line, text) == BLK_OK);
    TEST_CHECK(line.outcome == BLK_COLOURS_TOO_LONG);
    TEST_CHECK(line.state == start);
    // More than any line can have: not even its letters are looked at.
    line.text_bytes = UINT64_C(1) << 40U;
    TEST_CHECK(blk_lexer_line(lexer, &line) == BLK_OK);
    TEST_CHECK(line.outcome == BLK_COLOURS_TOO_LONG);
    TEST_CHECK(line_colour(&line, "int a = 1; /* b") == BLK_OK);
    TEST_CHECK(line.is_cut == 1);
    TEST_CHECK(line.tokens_count == 2);
    TEST_CHECK(line.state != start);
    languages_close();
}

// It has the tokens before the mistake, and then only one: none of the ones that it has is missing.
static void a_line_with_a_mistake_is_not_cut(void) {
    languages_open();
    blk_token tokens[TOKENS_MAX];
    for (uint32_t room = 1; room < TOKENS_MAX; room += 1) {
        blk_line_colours line = {.size = sizeof(line), .tokens = tokens, .tokens_max = room};
        TEST_CHECK(blk_lexer_start(lexer, language_find("ruby"), &line.state) == BLK_OK);
        TEST_CHECK(line_colour(&line, "a = 1 =end") == BLK_OK);
        TEST_CHECK(line.outcome == BLK_COLOURS_WRONG);
        TEST_CHECK(line.tokens_count == 1);
        TEST_CHECK(line.is_cut == 0);
    }
    languages_close();
}

// Writes a list or an object with two inside of it, and so on: as many ways to be inside of others
// as twice for each level. Answers how many bytes it has.
static uint32_t nested_write(char *text, uint32_t text_max, uint32_t depth_max) {
    uint32_t size = 0;
    uint32_t node = 1; // The two inside of it are twice its number, and one more.
    uint32_t depth = 0;
    while (true) {
        TEST_CHECK(size + 8U < text_max);
        if (depth < depth_max) {
            node *= 2U;
            depth += 1;
        } else {
            for (; node % 2U == 1 && node > 1; node /= 2U, depth -= 1) {
                TEST_CHECK(size + 8U < text_max);
                // The text has its size. NOLINTNEXTLINE(bugprone-not-null-terminated-result)
                (void)memcpy(&text[size], "],\n", 3);
                size += 3;
            }
            if (node == 1) return size;
            // NOLINTNEXTLINE(bugprone-not-null-terminated-result): the same.
            (void)memcpy(&text[size], "},\n", 3);
            size += 3;
            node += 1;
        }
        // NOLINTNEXTLINE(bugprone-not-null-terminated-result): the same.
        (void)memcpy(&text[size], node % 2U == 1 ? "[\n" : "{\n", 2);
        size += 2;
    }
}

typedef struct full_lines {
    uint32_t first;
    uint32_t count;
    uint32_t lines; // All of them.
} full_lines;

// Colours a text, going on from the state before each line that has no room for its own.
static full_lines text_colour(const char *text, uint32_t size, uint32_t language) {
    full_lines full = {.first = 0};
    blk_token tokens[TOKENS_MAX];
    blk_line_colours line = {.size = sizeof(line), .tokens = tokens, .tokens_max = TOKENS_MAX};
    TEST_CHECK(blk_lexer_start(lexer, language, &line.state) == BLK_OK);
    for (uint32_t at = 0; at < size; full.lines += 1) {
        const char *end = strchr(&text[at], '\n');
        TEST_CHECK(end != NULL);
        line.text = letters(&text[at]);
        line.text_bytes = (uint64_t)(end - &text[at]);
        at = (uint32_t)(end - text) + 1U;
        const uint32_t before = line.state;
        const blk_result result = blk_lexer_line(lexer, &line);
        TEST_CHECK(result == BLK_OK || result == BLK_LIMIT_REACHED);
        if (result == BLK_OK) continue;
        TEST_CHECK(line.state == before);
        if (full.count == 0) full.first = full.lines;
        full.count += 1;
    }
    return full;
}

// A text may need more states than there are. Clearing them does not help, and going on does
// (#392).
static void a_text_with_too_many_states(void) {
    static char text[80000];
    languages_open();
    const uint32_t language = language_find("json");
    const uint32_t size = nested_write(text, sizeof(text), NESTED_DEPTH);
    text[size] = '\0';
    const full_lines full = text_colour(text, size, language);
    TEST_CHECK(full.lines == NESTED_LINES);
    TEST_CHECK(full.first > 4096);
    TEST_CHECK(full.count > 0);
    TEST_CHECK(full.count < 100);
    blk_lexer_clear(lexer);
    const full_lines again = text_colour(text, size, language);
    TEST_CHECK(again.first == full.first);
    TEST_CHECK(again.count == full.count);
    languages_close();
}

static void what_is_not_there_is_said(void) {
    languages_open();
    uint32_t language = 7;
    TEST_CHECK(blk_language_find(languages, letters("nothing"), 7, &language) == BLK_NOTHING_TO_DO);
    TEST_CHECK(blk_language_find(languages, NULL, 0, &language) == BLK_NOTHING_TO_DO);
    TEST_CHECK(blk_language_find(languages, NULL, 1, &language) == BLK_INVALID);
    TEST_CHECK(blk_lexer_language_of_file(lexer, letters("a.nothing"), 9, NULL, 0, &language) ==
               BLK_NOTHING_TO_DO);
    TEST_CHECK(language == 7);
    static const char first[] = "#!/usr/bin/env python";
    TEST_CHECK(blk_lexer_language_of_file(
                   lexer, NULL, 0, letters(first), strlen(first), &language) == BLK_OK);
    TEST_CHECK(language == language_find("python"));
    const uint8_t *name = NULL;
    uint64_t size = 0;
    TEST_CHECK(blk_language_name(languages, UINT32_MAX, &name, &size) == BLK_INVALID);
    TEST_CHECK(blk_lexer_type(lexer, UINT32_MAX, &name, &size) == BLK_INVALID);
    uint32_t state = 0;
    TEST_CHECK(blk_lexer_start(lexer, UINT32_MAX, &state) == BLK_INVALID);
    languages_close();
}

static void what_the_app_gives_is_checked(void) {
    languages_open();
    blk_token tokens[TOKENS_MAX];
    blk_line_colours line = {
        .size = sizeof(line), .tokens = tokens, .tokens_max = TOKENS_MAX, .state = UNKNOWN_STATE};
    TEST_CHECK(line_colour(&line, "a") == BLK_INVALID);
    TEST_CHECK(blk_lexer_start(lexer, 0, &line.state) == BLK_OK);
    TEST_CHECK(line_colour(&line, "a\nb") == BLK_INVALID);
    TEST_CHECK(line_colour(&line, "a\xFF") == BLK_INVALID);
    line.tokens_max = 0;
    TEST_CHECK(line_colour(&line, "a") == BLK_INVALID);
    line.tokens_max = TOKENS_MAX;
    line.size = 1;
    TEST_CHECK(line_colour(&line, "a") == BLK_INVALID);
    line.size = sizeof(line);
    TEST_CHECK(line_colour(&line, "a") == BLK_OK);
    // Its numbers are of before, so the app starts again.
    blk_lexer_clear(lexer);
    TEST_CHECK(line_colour(&line, "a") == BLK_INVALID);
    languages_close();
    const blk_allocator allocator = app_allocator(&memory);
    blk_grammar bad = *blk_grammar_c();
    bad.numbers_count -= 1;
    const blk_grammar *grammars[] = {&bad, NULL};
    TEST_CHECK(blk_languages_create(&allocator, grammars, 1, &languages) == BLK_INVALID);
    grammars[0] = blk_grammar_c();
    TEST_CHECK(blk_languages_create(&allocator, grammars, 2, &languages) == BLK_INVALID);
    TEST_CHECK(blk_languages_create(&allocator, NULL, 0, &languages) == BLK_INVALID);
    TEST_CHECK(memory.alive == 0);
}

static void there_may_be_no_memory(void) {
    for (uint32_t turn = 1; turn <= 3; turn += 1) {
        memory = (app_memory){.fails_at = turn};
        const blk_allocator allocator = app_allocator(&memory);
        const blk_grammar *grammar = blk_grammar_c();
        const blk_result made = blk_languages_create(&allocator, &grammar, 1, &languages);
        TEST_CHECK(made == (turn < 3 ? BLK_OUT_OF_MEMORY : BLK_OK));
        if (made == BLK_OK) {
            TEST_CHECK(blk_lexer_create(&allocator, languages, &lexer) == BLK_OUT_OF_MEMORY);
            blk_languages_destroy(languages);
        }
        TEST_CHECK(memory.alive == 0);
    }
    memory = (app_memory){.fails_at = 0};
}

static void colour_without_a_lexer(void) {
    blk_line_colours line = {.size = sizeof(line)};
    (void)blk_lexer_line(NULL, &line);
}

static void misuse_stops_the_program(void) {
    TEST_CHECK_ASSERTS(colour_without_a_lexer, "lexer != NULL");
}

// An allocator without functions, as a struct of zeros (#148).
static void without_an_allocator(void) {
    memory = (app_memory){.allocations = 0};
    const blk_allocator none = {.context = NULL};
    blk_allocator allocator = app_allocator(&memory);
    const blk_grammar *grammar = blk_grammar_c();
    TEST_CHECK(blk_languages_create(&none, &grammar, 1, &languages) == BLK_INVALID);
    TEST_CHECK(blk_languages_create(&allocator, &grammar, 1, &languages) == BLK_OK);
    TEST_CHECK(blk_lexer_create(&none, languages, &lexer) == BLK_INVALID);
    allocator.release = NULL;
    TEST_CHECK(blk_lexer_create(&allocator, languages, &lexer) == BLK_INVALID);
    blk_languages_destroy(languages);
    const blk_document_options document = {.size = sizeof(document), .text_bytes_max = 100};
    blk_document *made = NULL;
    TEST_CHECK(blk_document_create(&document, &made) == BLK_INVALID);
    TEST_CHECK(memory.alive == 0);
}

int main(void) {
    static const test_case cases[] = {
        TEST_CASE(a_file_gets_its_colours),
        TEST_CASE(a_language_inside_of_another),
        TEST_CASE(a_line_that_is_too_much),
        TEST_CASE(a_line_with_a_mistake_is_not_cut),
        TEST_CASE(a_text_with_too_many_states),
        TEST_CASE(what_is_not_there_is_said),
        TEST_CASE(what_the_app_gives_is_checked),
        TEST_CASE(there_may_be_no_memory),
        TEST_CASE(misuse_stops_the_program),
        TEST_CASE(without_an_allocator),
    };
    return test_run(cases, sizeof(cases) / sizeof(cases[0]));
}

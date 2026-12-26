#include "edit/word_at.h"

#include "base/result.h"
#include "base/units.h"
#include "blinky.h"
#include "blinky_grammars.h"
#include "edit/cursor.h"
#include "edit/editor.h"
#include "edit/snippet_world.h"
#include "edit/tokens.h"
#include "rules/grammar.h"
#include "rules/language.h"
#include "rules/names.h"
#include "test.h"
#include "text/app.h"
#include "text/document.h"

#include <stdint.h>
#include <string.h>

// What `getWordAtPosition` says of one line: the columns of each word, or zeros for none. They are
// of Monaco, from one, and here all of them are also bytes.
typedef struct word_row {
    uint32_t column;
    uint32_t start;
    uint32_t end;
} word_row;

static void word_check(snippet_world *world, word_row row) {
    const bk_spot spot = {.line = {0}, .column = row.column - 1U};
    bk_word word = {.start = 0};
    const bk_result result = bk_word_at_spot(&world->editor, spot, &word);
    TEST_CHECK(result == (row.start == 0 ? BK_NOTHING_TO_DO : BK_OK));
    if (row.start == 0) return;
    TEST_CHECK(word.start == row.start - 1U);
    TEST_CHECK(word.end == row.end - 1U);
}

// `Get word at position`.
static void words_of_a_plain_text(void) {
    static const word_row rows[] = {{1, 1, 5}, {2, 1, 5}, {4, 1, 5}, {5, 1, 5}, {6, 6, 10},
        {19, 15, 19}, {20, 0, 0}, {21, 21, 26}, {26, 21, 26}, {27, 0, 0}, {28, 0, 0}};
    snippet_world world;
    snippet_world_open(&world, "This text has some  words. ");
    for (uint32_t row = 0; row < sizeof(rows) / sizeof(rows[0]); row += 1) {
        word_check(&world, rows[row]);
    }
    snippet_world_close(&world);
}

static bk_name name_of(const char *text) {
    return (bk_name){.text = (const uint8_t *)text, .size = (uint32_t)strlen(text)};
}

static bk_languages *languages_open(app_memory *memory) {
    const blk_grammar *grammars[] = {blk_grammar_c(), blk_grammar_html(), blk_grammar_css()};
    const blk_allocator allocator = app_allocator(memory);
    bk_languages *languages = NULL;
    TEST_CHECK(bk_languages_create(&allocator, grammars, 3, &languages) == BK_OK);
    return languages;
}

// `getWordAtPosition at embedded language boundaries`: each `x` is of another language.
static void words_where_two_languages_meet(void) {
    static const word_row rows[] = {
        {1, 1, 3}, {2, 1, 3}, {3, 1, 3}, {4, 4, 6}, {5, 4, 6}, {6, 4, 6}, {7, 7, 9}};
    app_memory memory = {.allocations = 0};
    bk_languages *languages = languages_open(&memory);
    snippet_world world;
    snippet_world_open(&world, "ab<xx>ab<x>");
    const uint32_t c = bk_languages_find(languages, name_of("c"));
    const uint32_t html = bk_languages_find(languages, name_of("html"));
    const bk_token tokens[] = {{.start = 0, .language = c}, {.start = 3, .language = html},
        {.start = 5, .language = c}, {.start = 9, .language = html}, {.start = 10, .language = c}};
    const uint32_t line_first[] = {0, 5};
    bk_editor_language(&world.editor, languages, c);
    world.editor.tokens = (bk_tokens){.source = BK_TOKENS_GIVEN,
        .version = world.document->version,
        .tokens = tokens,
        .line_first = line_first,
        .lines_count = 1};
    for (uint32_t row = 0; row < sizeof(rows) / sizeof(rows[0]); row += 1) {
        word_check(&world, rows[row]);
    }
    // Without its tokens, the line has only the language of the text, and nothing asks for them.
    world.editor.tokens.version += 1;
    word_check(&world, (word_row){.column = 4, .start = 4, .end = 6});
    TEST_CHECK(!world.editor.ask.has_need);
    snippet_world_close(&world);
    bk_languages_destroy(languages);
}

// Many places of one line, in any order, are the same as each one with the line read again: what
// was kept of the last place is not of another one (#518).
static void one_line_is_read_for_many_places(void) {
    static const char letters[] = "ab-< .";
    app_memory memory = {.allocations = 0};
    bk_languages *languages = languages_open(&memory);
    test_random random = {.state = 518};
    for (uint32_t round = 0; round < 200U; round += 1) {
        char text[41] = "";
        bk_token tokens[41];
        const uint32_t size = 1U + test_random_next(&random) % 40U;
        uint32_t count = 0;
        for (uint32_t at = 0; at < size; at += 1) {
            text[at] = letters[test_random_next(&random) % 6U];
            if (at > 0 && test_random_next(&random) % 4U > 0) continue;
            tokens[count] = (bk_token){.start = at, .language = test_random_next(&random) % 3U};
            count += 1;
        }
        const uint32_t line_first[] = {0, count};
        snippet_world world;
        snippet_world_open(&world, text);
        bk_editor_language(&world.editor, languages, 0);
        world.editor.tokens = (bk_tokens){.source = BK_TOKENS_GIVEN,
            .version = world.document->version,
            .tokens = tokens,
            .line_first = line_first,
            .lines_count = 1};
        bk_word_line read = {.has_text = false};
        for (uint32_t step = 0; step < 60U; step += 1) {
            const uint32_t column = test_random_next(&random) % (size + 1U);
            bk_word alone = {.start = 0};
            bk_word word = {.start = 0};
            const bk_result expected = bk_word_at_spot(
                &world.editor, (bk_spot){.column = column}, &alone);
            TEST_CHECK(bk_word_line_read(&world.editor, (bk_line){0}, &read));
            TEST_CHECK(bk_word_in_line(&world.editor, &read, column, &word) == expected);
            if (expected != BK_OK) continue;
            TEST_CHECK(word.start == alone.start && word.end == alone.end);
        }
        snippet_world_close(&world);
    }
    bk_languages_destroy(languages);
}

// `issue #61296`, with the words of CSS: the letter in the middle is in none of them.
static void words_around_an_emoji(void) {
    app_memory memory = {.allocations = 0};
    bk_languages *languages = languages_open(&memory);
    snippet_world world;
    snippet_world_open(&world, ".\xF0\x9F\x90\xB7-a-b");
    bk_editor_language(&world.editor, languages, bk_languages_find(languages, name_of("css")));
    word_check(&world, (word_row){.column = 1, .start = 1, .end = 2});
    word_check(&world, (word_row){.column = 2, .start = 1, .end = 2});
    for (uint32_t column = 6; column <= 10; column += 1) {
        word_check(&world, (word_row){.column = column, .start = 6, .end = 10});
    }
    snippet_world_close(&world);
    bk_languages_destroy(languages);
}

static void token_check(snippet_world *world, bk_spot spot, bk_token expected, uint32_t end) {
    uint32_t kind = 99;
    const bk_word token = bk_token_at_spot(&world->editor, spot, &kind);
    TEST_CHECK(token.start == expected.start && token.end == end);
    TEST_CHECK(kind == expected.kind);
    TEST_CHECK(!world->editor.ask.has_need);
}

// Each place has the token that starts there or before it, and the language of that token says
// what a word is: `-` is a letter for CSS and not for C.
static void tokens_and_whole_words(void) {
    app_memory memory = {.allocations = 0};
    bk_languages *languages = languages_open(&memory);
    snippet_world world;
    snippet_world_open(&world, "ab 'c' d-e\nlast");
    const uint32_t c = bk_languages_find(languages, name_of("c"));
    const uint32_t css = bk_languages_find(languages, name_of("css"));
    const bk_token tokens[] = {{.start = 0, .language = c},
        {.start = 3, .language = c, .kind = BK_CODE_STRING}, {.start = 6, .language = css}};
    const uint32_t line_first[] = {0, 3};
    // Without a language, a text has one token in each line and the words of Monaco.
    token_check(&world, (bk_spot){.column = 4}, (bk_token){.start = 0}, 10);
    token_check(&world, (bk_spot){.line = {1}, .column = 4}, (bk_token){.start = 0}, 4);
    TEST_CHECK(bk_word_is_whole(&world.editor, (bk_spot){.column = 0}, name_of("one")));
    TEST_CHECK(!bk_word_is_whole(&world.editor, (bk_spot){.column = 0}, name_of("one two")));
    TEST_CHECK(!bk_word_is_whole(&world.editor, (bk_spot){.column = 0}, name_of(" one")));
    TEST_CHECK(!bk_word_is_whole(&world.editor, (bk_spot){.column = 0}, name_of("()")));
    bk_editor_language(&world.editor, languages, c);
    world.editor.tokens = (bk_tokens){.source = BK_TOKENS_GIVEN,
        .version = world.document->version,
        .tokens = tokens,
        .line_first = line_first,
        .lines_count = 1};
    for (uint32_t column = 0; column <= 10U; column += 1) {
        const uint32_t index = column < 3U ? 0U : column < 6U ? 1U : 2U;
        const bk_spot spot = {.column = column};
        token_check(&world, spot, tokens[index], index == 2U ? 10U : tokens[index + 1U].start);
        TEST_CHECK(bk_word_is_whole(&world.editor, spot, name_of("d_e")));
        TEST_CHECK(bk_word_is_whole(&world.editor, spot, name_of("d-e")) == (index == 2U));
    }
    // Tokens of another version are not ready, and nobody asks for them.
    world.editor.tokens.version += 1;
    token_check(&world, (bk_spot){.column = 8}, (bk_token){.start = 0}, 10);
    TEST_CHECK(!bk_word_is_whole(&world.editor, (bk_spot){.column = 8}, name_of("d-e")));
    snippet_world_close(&world);
    bk_languages_destroy(languages);
}

static void a_long_line_is_a_limit(void) {
    snippet_world world;
    snippet_world_open(&world, "one two");
    bk_word word = {.start = 0};
    const uint32_t line_bytes_max = world.editor.line_bytes_max;
    world.editor.line_bytes_max = 6;
    TEST_CHECK(bk_word_at_spot(&world.editor, (bk_spot){.column = 1}, &word) == BK_LIMIT_REACHED);
    world.editor.line_bytes_max = line_bytes_max;
    TEST_CHECK(bk_word_at_spot(&world.editor, (bk_spot){.column = 1}, &word) == BK_OK);
    snippet_world_close(&world);
}

int main(void) {
    static const test_case cases[] = {
        TEST_CASE(words_of_a_plain_text),
        TEST_CASE(words_where_two_languages_meet),
        TEST_CASE(one_line_is_read_for_many_places),
        TEST_CASE(words_around_an_emoji),
        TEST_CASE(tokens_and_whole_words),
        TEST_CASE(a_long_line_is_a_limit),
    };
    return test_run(cases, sizeof(cases) / sizeof(cases[0]));
}

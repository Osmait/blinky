#include "language/block_at.h"

#include "edit/cursor.h"
#include "edit/tokens.h"
#include "language/bracket_world.h"
#include "rules/grammar.h"
#include "rules/language.h"
#include "test.h"

#include <stdbool.h>
#include <stddef.h>
#include <stdint.h>
#include <stdio.h>
#include <string.h>

static bracket_world self;

// What is selected at a column, from 1 on as in Monaco. NULL if it is not a block.
static void check(const char *text, uint32_t column, const char *expected) {
    bk_inside block = {.start = 0};
    const bk_spot spot = {.line = {0}, .column = column - 1U};
    const bool is_there = bk_block_at(&self.editor, &self.pairs, spot, &block);
    const bool is_right = is_there == (expected != NULL) &&
                          (!is_there ||
                              (block.end - block.start == strlen(expected) &&
                                  memcmp(&text[block.start], expected, strlen(expected)) == 0));
    if (!is_right) (void)printf("%s at %u: %u-%u\n", text, column, block.start, block.end);
    TEST_CHECK(is_right);
}

static void check_code(const char *text, uint32_t column, const char *expected) {
    bracket_world_open(&self, text, 1000);
    TEST_CHECK(bracket_world_run(&self));
    check(text, column, expected);
    bracket_world_close(&self);
}

// `viewController.test.ts`, which moves the mouse: here only what it asks to the text.
static void between_two_brackets(void) {
    check_code("var x = { hello };", 10, " hello ");
    check_code("var x = { hello };", 17, " hello ");
    check_code("function foo(arg1, arg2) {}", 14, "arg1, arg2");
    check_code("function foo(arg1, arg2) {}", 24, "arg1, arg2");
    check_code("const arr = [ 1, 2, 3 ];", 14, " 1, 2, 3 ");
    check_code("const arr = [ 1, 2, 3 ];", 23, " 1, 2, 3 ");
    check_code("var x = { a: { b: 123 }};", 15, " b: 123 ");
    check_code("var x = {};", 10, "");
}

static void outside_of_them_there_is_no_block(void) {
    check_code("var x = { hello };", 9, NULL);
    check_code("var x = { hello };", 18, NULL);
    check_code("var x = { hello };", 12, NULL);
    check_code("var x = { hello", 10, NULL);
    check_code("{ a }", 1, NULL);
    check_code("{ a }", 2, " a ");
    check_code("{ a }", 6, NULL);
    check_code("", 1, NULL);
}

static void between_two_quotes(void) {
    check_code("var x = \"hello\";", 10, "hello");
    check_code("var x = \"hello\";", 15, "hello");
    check_code("var x = 'hello';", 10, "hello");
    check_code("var x = `hello`;", 10, "hello");
    check_code("var x = \"hello\\\"world\";", 10, "hello\\\"world");
    check_code("var x = \"\";", 10, "");
    check_code("var x = \"hello world\";", 16, NULL);
    check_code("var x = \"hello world\";", 9, NULL);
    check_code("var x = \"hello", 10, NULL);
    check_code("var x = \"\xD7\xA9\xD7\x9C\";", 10, NULL);
}

typedef struct span {
    uint32_t start;
    uint32_t kind;
} span;

// The tokens are the ones of a theme, not the ones of the language.
static void check_spans(
    const char *text, const span *spans, uint32_t count, uint32_t column, const char *expected) {
    bk_token tokens[8];
    TEST_CHECK(count <= 8U);
    for (uint32_t index = 0; index < count; index += 1) {
        tokens[index] = (bk_token){
            .start = spans[index].start, .language = BK_INDEX_NONE, .kind = spans[index].kind};
    }
    const uint32_t line_first[] = {0, count};
    bracket_world_open(&self, text, 1000);
    self.editor.tokens = (bk_tokens){.source = BK_TOKENS_GIVEN,
        .version = self.document->version,
        .tokens = tokens,
        .line_first = line_first,
        .lines_count = 1};
    check(text, column, expected);
    bracket_world_close(&self);
}

static void a_string_in_many_tokens(void) {
    static const span parts[] = {{0, BK_CODE_PLAIN}, {8, BK_CODE_STRING}, {9, BK_CODE_STRING},
        {14, BK_CODE_STRING}, {16, BK_CODE_STRING}, {21, BK_CODE_STRING}, {22, BK_CODE_PLAIN}};
    check_spans("var x = \"hello\\\"world\";", parts, 7, 10, "hello\\\"world");
}

static void quotes_that_are_not_of_the_string(void) {
    static const span apart[] = {{0, BK_CODE_PLAIN}, {8, BK_CODE_PLAIN}, {9, BK_CODE_STRING},
        {20, BK_CODE_PLAIN}, {21, BK_CODE_PLAIN}};
    check_spans("var x = \"hello world\";", apart, 5, 10, NULL);
    // It is cut at the brackets that it has.
    static const span cut[] = {{0, BK_CODE_PLAIN}, {8, BK_CODE_STRING}, {11, BK_CODE_PLAIN},
        {13, BK_CODE_STRING}, {16, BK_CODE_PLAIN}};
    check_spans("var x = \"a {} b\";", cut, 5, 10, NULL);
    // One alone: Monaco selects the quote.
    static const span alone[] = {{0, BK_CODE_PLAIN}, {8, BK_CODE_STRING}};
    check_spans("var x = \"", alone, 2, 10, NULL);
    check_spans("var x = \"", alone, 2, 9, NULL);
}

// Monaco looks at no more than the tokens around, and there it selects all of it.
static void quotes_that_are_not_of_a_string(void) {
    static const span plain[] = {{0, BK_CODE_PLAIN}};
    static const span comment[] = {{0, BK_CODE_COMMENT}};
    check_spans("\"a\" + \"b\"", plain, 1, 2, NULL);
    check_spans("\"a\" + \"b\"", plain, 1, 9, NULL);
    check_spans("\"a\" + \"b\"", comment, 1, 2, NULL);
    static const span before[] = {{0, BK_CODE_PLAIN}, {3, BK_CODE_STRING}};
    check_spans("\"a \"b\"", before, 2, 2, NULL);
    check_spans("\"a \"b\"", before, 2, 5, "b");
    static const span after[] = {{0, BK_CODE_STRING}, {3, BK_CODE_PLAIN}};
    check_spans("\"a\" b\"", after, 2, 6, NULL);
    check_spans("\"a\" b\"", after, 2, 2, "a");
}

int main(void) {
    static const test_case cases[] = {
        TEST_CASE(between_two_brackets),
        TEST_CASE(outside_of_them_there_is_no_block),
        TEST_CASE(between_two_quotes),
        TEST_CASE(a_string_in_many_tokens),
        TEST_CASE(quotes_that_are_not_of_the_string),
        TEST_CASE(quotes_that_are_not_of_a_string),
    };
    return test_run(cases, sizeof(cases) / sizeof(cases[0]));
}

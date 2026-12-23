#include "language/server_tokens.h"

#include "base/result.h"
#include "base/tree_nodes.h"
#include "base/units.h"
#include "language/given_tokens.h"
#include "test.h"
#include "text/app.h"
#include "text/blocks.h"
#include "text/document.h"
#include "text/positions.h"
#include "text/reader.h"

#include <stdbool.h>
#include <stddef.h>
#include <stdint.h>

#define TEXT_MAX 4096U
#define NUMBERS_MAX 1000U
#define TOKENS_MAX (NUMBERS_MAX / BK_SERVER_TOKEN_NUMBERS)

static bk_given_token found[TOKENS_MAX];

// The style of the tests of Monaco: `st7` has the colour 7, so `st0` has none. The names go up to
// `context`.
static uint32_t value_of_name(void *context, uint32_t type, uint32_t modifiers) {
    const uint32_t names = *(const uint32_t *)context;
    TEST_CHECK(modifiers == 0);
    return type == 0 || type >= names ? BK_GIVEN_NONE : type;
}

static uint32_t read_all(const bk_document *document, const uint32_t *numbers, uint32_t count,
    uint32_t names, uint32_t *wrong) {
    const bk_reader reader = bk_document_reader(document);
    const bk_server_tokens said = {.numbers = numbers,
        .count = count,
        .encoding = BK_ENCODING_UTF16,
        .value_of = value_of_name,
        .context = &names};
    return bk_server_tokens_read(&reader, &said, found, wrong);
}

typedef struct expected_token {
    uint32_t line;
    uint32_t start;
    uint32_t end;
    uint32_t value;
} expected_token;

// Lines of 60 letters, so that every column is there.
static void check_bad(const uint32_t *numbers, uint32_t count, uint32_t names,
    const expected_token *expected, uint32_t expected_count) {
    static char text[TEXT_MAX];
    for (uint32_t at = 0; at < 61U * 4U; at += 1) text[at] = at % 61U == 60U ? '\n' : 'x';
    app_memory memory = {.allocations = 0};
    bk_document *document = app_document(&memory, text, TEXT_MAX);
    uint32_t wrong = 0;
    TEST_CHECK(read_all(document, numbers, count, names, &wrong) == expected_count);
    TEST_CHECK(wrong > 0);
    for (uint32_t index = 0; index < expected_count; index += 1) {
        const expected_token *own = &expected[index];
        TEST_CHECK(found[index].start == (own->line * 61U) + own->start);
        TEST_CHECK(found[index].end == (own->line * 61U) + own->end);
        TEST_CHECK(found[index].value == own->value);
    }
    TEST_CHECK(bk_document_destroy(document) == BK_OK);
}

#define COUNT(list) (sizeof(list) / sizeof((list)[0]))

// The three tests of `semanticTokensProviderStyling.test.ts`.
static void wrong_tokens_of_real_servers(void) {
    static const uint32_t java[] = {0, 13, 16, 1, 0, 1, 2, 6, 2, 0, 0, 7, 6, 3, 0, 0, 15, 8, 4, 0,
        0, 17, 1, 5, 0, 0, 7, 5, 6, 0, 1, 12, 8, 7, 0, 0, 19, 5, 8, 0, 0, 7, 1, 9, 0, 0,
        4294967294U, 5, 10, 0};
    static const expected_token of_java[] = {{0, 13, 29, 1}, {1, 2, 8, 2}, {1, 9, 15, 3},
        {1, 24, 32, 4}, {1, 41, 42, 5}, {1, 48, 53, 6}, {2, 12, 20, 7}, {2, 31, 36, 8},
        {2, 38, 39, 9}};
    check_bad(java, COUNT(java), 11, of_java, COUNT(of_java));
    static const uint32_t docker[] = {0, 0, 3, 0, 0, 0, 4, 2, 2, 0, 0, 2, 3, 8, 0, 0, 3, 1, 9, 0, 0,
        1, 1, 10, 0, 0, 1, 4, 8, 0, 0, 4, 4294967292U, 2, 0, 0, 4294967292U, 4294967294U, 8, 0, 0,
        4294967294U, 1, 9, 0, 0, 1, 1, 10, 0, 0, 1, 3, 8, 0, 0, 3, 4294967291U, 8, 0, 0,
        4294967291U, 1, 9, 0, 0, 1, 1, 10, 0, 0, 1, 4, 8, 0};
    static const expected_token of_docker[] = {
        {0, 4, 6, 2}, {0, 6, 9, 8}, {0, 9, 10, 9}, {0, 11, 15, 8}};
    check_bad(docker, COUNT(docker), 10, of_docker, COUNT(of_docker));
    static const uint32_t q[] = {0, 11, 1, 1, 0, 0, 4, 1, 1, 0, 0, 4294967289U, 1, 1, 0};
    static const expected_token of_q[] = {{0, 11, 12, 1}, {0, 15, 16, 1}};
    check_bad(q, COUNT(q), 6, of_q, COUNT(of_q));
}

// Issue 149412 of `documentSemanticTokens.test.ts`: it starts three lines before the text.
static void a_token_before_the_text(void) {
    app_memory memory = {.allocations = 0};
    bk_document *document = app_document(&memory, "Hello world", TEXT_MAX);
    static const uint32_t numbers[] = {4294967293U, 0, 7, 16, 0, 1, 4, 3, 11, 0};
    uint32_t wrong = 0;
    TEST_CHECK(read_all(document, numbers, COUNT(numbers), 20, &wrong) == 0);
    TEST_CHECK(wrong == 2);
    // And it comes back to the text.
    static const uint32_t back[] = {4294967293U, 0, 7, 16, 0, 3, 6, 5, 11, 0};
    TEST_CHECK(read_all(document, back, COUNT(back), 20, &wrong) == 1);
    TEST_CHECK(wrong == 1);
    TEST_CHECK(found[0].start == 6 && found[0].end == 11 && found[0].value == 11);
    TEST_CHECK(bk_document_destroy(document) == BK_OK);
}

// Random ones, against finding each place from the start of the text.
static void columns_of_each_encoding(void) {
    static const char *const letters[] = {"a", "b", " ", "é", "漢", "😀", "\n"};
    static uint32_t names = UINT32_MAX;
    test_random random = {.state = 5};
    for (uint32_t round = 0; round < 600U; round += 1) {
        char text[1024];
        uint32_t size = 0;
        const uint32_t letters_count = test_random_next(&random) % 200U;
        for (uint32_t index = 0; index < letters_count; index += 1) {
            for (const char *at = letters[test_random_next(&random) % COUNT(letters)]; *at != 0;
                at += 1) {
                text[size] = *at;
                size += 1;
            }
        }
        text[size] = 0;
        app_memory memory = {.allocations = 0};
        bk_document *document = app_document(&memory, text, TEXT_MAX);
        const bk_reader reader = bk_document_reader(document);
        const bk_encoding encoding = (bk_encoding)(round % 3U);
        uint32_t numbers[50U * BK_SERVER_TOKEN_NUMBERS];
        bk_given_token expected[50];
        uint32_t expected_count = 0;
        bk_range range = {.start = {.line = {0}, .column = 0}};
        for (uint32_t index = 0; index < 50U; index += 1) {
            const uint32_t lines = test_random_next(&random) % 4U == 0 ? 1U : 0U;
            const uint32_t columns = test_random_next(&random) % 4U;
            const uint32_t own = 1U + (test_random_next(&random) % 4U);
            // The next one starts at the end of this one or after it.
            const uint32_t more = lines == 0 && index > 0 ? range.end.column - range.start.column
                                                          : 0;
            uint32_t *at = &numbers[(size_t)index * BK_SERVER_TOKEN_NUMBERS];
            at[0] = lines;
            at[1] = columns + more;
            at[2] = own;
            at[3] = index + 1U;
            at[4] = 0;
            range.start.line.at += lines;
            range.start.column = lines == 0 ? range.start.column + at[1] : at[1];
            range.end = (bk_position){.line = range.start.line, .column = range.start.column + own};
            if (range.start.line.at >= bk_line_count(&reader)) continue;
            const bk_places places = bk_range_find(&reader, &range, encoding);
            uint32_t start = places.start.of[BK_SUM_BYTES];
            const uint32_t end = places.end.of[BK_SUM_BYTES];
            // Two tokens that share a letter: the first one has it.
            if (expected_count > 0 && start < expected[expected_count - 1U].end) {
                start = expected[expected_count - 1U].end;
            }
            if (start >= end) continue;
            expected[expected_count] = (bk_given_token){
                .start = start, .end = end, .value = index + 1U};
            expected_count += 1;
        }
        const bk_server_tokens said = {.numbers = numbers,
            .count = 50U * BK_SERVER_TOKEN_NUMBERS,
            .encoding = encoding,
            .value_of = value_of_name,
            .context = &names};
        uint32_t wrong = 0;
        TEST_CHECK(bk_server_tokens_read(&reader, &said, found, &wrong) == expected_count);
        TEST_CHECK(wrong == 50U - expected_count);
        for (uint32_t index = 0; index < expected_count; index += 1) {
            TEST_CHECK(found[index].start == expected[index].start);
            TEST_CHECK(found[index].end == expected[index].end);
            TEST_CHECK(found[index].value == expected[index].value);
        }
        TEST_CHECK(bk_document_destroy(document) == BK_OK);
    }
}

static void changes_of_an_answer(void) {
    static const uint32_t old[] = {1, 2, 3, 4, 5, 6, 7, 8, 9, 10};
    static const uint32_t fresh[] = {20, 21, 22};
    uint32_t made[32];
    uint32_t count = 0;
    const bk_server_edit edits[] = {{.start = 0, .removed = 1, .numbers = fresh, .count = 2},
        {.start = 1, .removed = 0, .numbers = &fresh[2], .count = 1},
        {.start = 8, .removed = 2, .numbers = NULL, .count = 0}};
    bk_server_change change = {.numbers = old, .count = 10, .edits = edits, .edits_count = 3};
    TEST_CHECK(bk_server_tokens_change(&change, made, 32, &count) == BK_OK);
    static const uint32_t expected[] = {20, 21, 22, 2, 3, 4, 5, 6, 7, 8};
    TEST_CHECK(count == COUNT(expected));
    for (uint32_t index = 0; index < count; index += 1) TEST_CHECK(made[index] == expected[index]);
    TEST_CHECK(bk_server_tokens_change(&change, made, 9, &count) == BK_LIMIT_REACHED);
    // Without edits it is the same, and with all of it out nothing is left.
    change.edits_count = 0;
    TEST_CHECK(bk_server_tokens_change(&change, made, 32, &count) == BK_OK && count == 10);
    const bk_server_edit all = {.start = 0, .removed = 10};
    change.edits = &all;
    change.edits_count = 1;
    TEST_CHECK(bk_server_tokens_change(&change, made, 32, &count) == BK_OK && count == 0);
    // Out of the answer, more than there are, and one before another.
    const bk_server_edit out[] = {{.start = 11}, {.start = 5, .removed = 6}};
    for (uint32_t index = 0; index < 2U; index += 1) {
        change.edits = &out[index];
        TEST_CHECK(bk_server_tokens_change(&change, made, 32, &count) == BK_INVALID);
    }
    const bk_server_edit crossed[] = {{.start = 4, .removed = 2}, {.start = 5}};
    change.edits = crossed;
    change.edits_count = 2;
    TEST_CHECK(bk_server_tokens_change(&change, made, 32, &count) == BK_INVALID);
}

int main(void) {
    static const test_case cases[] = {
        TEST_CASE(wrong_tokens_of_real_servers),
        TEST_CASE(a_token_before_the_text),
        TEST_CASE(columns_of_each_encoding),
        TEST_CASE(changes_of_an_answer),
    };
    return test_run(cases, sizeof(cases) / sizeof(cases[0]));
}

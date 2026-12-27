// What the colours cost when a match has four times as many nodes, or a tree four times as many
// levels, counted as in `growth_test`: all the work, and the most that one call does.
//
// Usage: ts_growth_test, or ts_growth_deep_test deep. In the second one the work of tree-sitter
// itself is in the numbers too.
#define BLK_UNSTABLE
#include "blinky_treesitter.h"

#include "growth.h"

#include "api/convert.h"
#include "api/objects.h"
#include "blinky.h"
#include "language/given_tokens.h"
#include "test.h"
#include "text/app.h"
#include "text/marks.h"

#include <stdbool.h>
#include <stddef.h>
#include <stdint.h>
#include <stdio.h>
#include <string.h>

#define COMMENTS 500U
#define TIMES 4U
#define STEPS_MANY 100000U
#define STEPS_FEW 4U
#define WORK_SMALL 3000U // As in `growth_test`.
#define WORK_PLACE 32U   // To look where a node is.
#define WORK_SAME 200U   // To compare the texts of two.
#define LEVELS 16800U    // Four times as many are more than 16 bits.
#define TEXT_BYTES_MAX (1U << 20U)

// A text of lines that are all the same.
typedef struct growing_text {
    const char *start;
    const char *line;
    const char *end;
} growing_text;

static const growing_text comments_text = {.start = "", .line = "// NOTE a\n", .end = ""};
// One level for each operator.
static const growing_text levels_text = {.start = "int a = 1\n", .line = "+ b\n", .end = ";\n"};

typedef struct cost {
    uint64_t all;
    uint64_t most;   // Of one call.
    uint64_t first;  // Until the first colours.
    uint32_t tokens; // With a colour.
} cost;

static uint32_t value_of_name(void *context, const char *name, uint32_t name_bytes) {
    (void)context;
    return name_bytes == 1U && name[0] == 'a' ? 1U : BLK_PIECE_NO_TYPE;
}

static cost colours_cost(blk_ts_parse *parse, blk_given *given, uint32_t steps) {
    cost found = {.all = 0};
    uint32_t state = BLK_TS_MORE;
    while (state != BLK_TS_END) {
        growth_work_start();
        state = blk_ts_parse_run(parse, steps);
        const uint64_t work = growth_work();
        TEST_CHECK(state != BLK_TS_FULL);
        found.all += work;
        if (work > found.most) found.most = work;
        if (state != BLK_TS_ANSWER) continue;
        if (found.first == 0) found.first = found.all;
        uint32_t left_out = 0;
        TEST_CHECK(blk_ts_parse_publish(parse, given, &left_out) == BLK_OK && left_out == 0);
    }
    return found;
}

// How many comments have their colour.
static uint32_t tokens_count(blk_document *document, blk_given *given) {
    const bk_given *inside = bk_api_given(given, bk_api_document_const(document));
    TEST_CHECK(inside != NULL);
    const uint32_t end = (uint32_t)blk_text_end(blk_document_text(document)).byte;
    bk_given_walk walk = bk_given_search(inside, (bk_mark_range){.start = 0, .end = end});
    bk_given_token token;
    uint32_t count = 0;
    while (bk_given_next(inside, &walk, &token)) count += 1;
    return count;
}

static cost cost_of(const char *query, const growing_text *of, uint32_t lines, uint32_t steps) {
    static char text[TEXT_BYTES_MAX];
    static app_memory memory;
    size_t bytes = strlen(of->start);
    const size_t line_bytes = strlen(of->line);
    TEST_CHECK(bytes + (lines * line_bytes) + strlen(of->end) < sizeof(text));
    memcpy(text, of->start, bytes);
    for (uint32_t at = 0; at < lines; at += 1) {
        memcpy(&text[bytes], of->line, line_bytes);
        bytes += line_bytes;
    }
    memcpy(&text[bytes], of->end, strlen(of->end));
    bytes += strlen(of->end);
    const blk_allocator allocator = app_allocator(&memory);
    const blk_document_options options = {.size = sizeof(options),
        .allocator = allocator,
        .text = (const uint8_t *)text,
        .text_bytes = bytes,
        .text_bytes_max = sizeof(text)};
    blk_document *document = NULL;
    TEST_CHECK(blk_document_create(&options, &document) == BLK_OK);
    const blk_ts_language_options language_options = {.size = sizeof(language_options),
        .query_bytes = (uint32_t)strlen(query),
        .grammar = blk_ts_grammar_c(),
        .query = query,
        .value_of = value_of_name};
    blk_ts_language *language = NULL;
    uint32_t error_byte = 0;
    TEST_CHECK(
        blk_ts_language_create(&allocator, &language_options, &language, &error_byte) == BLK_OK);
    const blk_ts_parse_options parse_options = {.size = sizeof(parse_options),
        .block_bytes = 64U << 20U,
        .stack_bytes = 256U << 10U,
        .tokens_max = 8192,
        .steps_max = 100000};
    blk_ts_parse *parse = NULL;
    TEST_CHECK(blk_ts_parse_create(&allocator, language, &parse_options, &parse) == BLK_OK);
    blk_given *given = NULL;
    TEST_CHECK(
        blk_given_create(&allocator, document, 8192, BLK_GIVEN_KEEPS_LINES, &given) == BLK_OK);
    TEST_CHECK(blk_ts_parse_begin(parse, document, 0) == BLK_OK);
    cost found = colours_cost(parse, given, steps);
    found.tokens = tokens_count(document, given);
    blk_given_destroy(given);
    blk_ts_parse_destroy(parse);
    blk_ts_language_destroy(language);
    TEST_CHECK(blk_document_destroy(document) == BLK_OK && memory.alive == 0);
    return found;
}

static void conditions_of_a_long_match(void) {
    static const struct {
        const char *query;
        uint32_t tokens; // Of the comments of the large text.
        uint32_t whole;  // What one call does with each node of a match, which it takes whole.
    } rows[] = {
        {"((comment)+ @a (#match? @a \"NOTE\"))", COMMENTS * TIMES, WORK_PLACE},
        {"((comment)+ @a (#match? @a \"DONE\"))", 0, WORK_PLACE},
        {"((comment)+ @a (#any-of? @a \"// a\" \"// NOTE a\"))", COMMENTS * TIMES, WORK_PLACE},
        // Two matches with the same nodes, which come by turns.
        {"((comment)+ @a (#match? @a \"NOTE\")) ((comment)+ @a (#match? @a \"a$\"))",
            COMMENTS * TIMES, WORK_PLACE},
        {"((comment)+ @a (#eq? @a @a))", COMMENTS * TIMES, WORK_PLACE + WORK_SAME},
    };
    for (uint32_t index = 0; index < sizeof(rows) / sizeof(rows[0]); index += 1) {
        // tree-sitter gives the start of a match again after each pause of its own, so all the work
        // is counted without any.
        const char *query = rows[index].query;
        const uint64_t small = cost_of(query, &comments_text, COMMENTS, STEPS_MANY).all;
        const cost large = cost_of(query, &comments_text, COMMENTS * TIMES, STEPS_MANY);
        const uint64_t small_most = cost_of(query, &comments_text, COMMENTS, STEPS_FEW).most;
        const cost paused = cost_of(query, &comments_text, COMMENTS * TIMES, STEPS_FEW);
        const uint64_t most_more = WORK_SMALL + ((uint64_t)rows[index].whole * COMMENTS * TIMES);
        const bool is_right = large.all <= small * TIMES * 5U / 4U &&
                              paused.most <= (small_most * 5U / 4U) + most_more;
        if (!is_right) {
            (void)fprintf(stderr, "%s: all %llu of %llu, in one call %llu of %llu\n", query,
                (unsigned long long)large.all, (unsigned long long)small,
                (unsigned long long)paused.most, (unsigned long long)small_most);
        }
        TEST_CHECK(is_right);
        TEST_CHECK(large.tokens == rows[index].tokens && paused.tokens == rows[index].tokens);
    }
}

// Every level starts a match that fails, and it has to end there: deep ones were never closed. The
// first answer goes through all the levels, and each one of the others does it again up to its part
// of the text, so only the first one costs as much as there is.
static void a_tree_of_many_levels(void) {
    static const char query[] = "(binary_expression left: (number_literal) @a)";
    const cost small = cost_of(query, &levels_text, LEVELS, STEPS_MANY);
    const cost large = cost_of(query, &levels_text, LEVELS * TIMES, STEPS_MANY);
    const bool is_right = large.first <= small.first * TIMES * 5U / 4U;
    if (!is_right) {
        (void)fprintf(stderr, "the first colours %llu of %llu\n", (unsigned long long)large.first,
            (unsigned long long)small.first);
    }
    TEST_CHECK(is_right);
    TEST_CHECK(small.tokens == 1 && large.tokens == 1);
}

int main(int argc, char **argv) {
    static const test_case cases[] = {
        TEST_CASE(conditions_of_a_long_match),
        TEST_CASE(a_tree_of_many_levels),
    };
    const bool is_deep = argc > 1 && strcmp(argv[1], "deep") == 0;
    return test_run(&cases[is_deep ? 1 : 0], 1);
}

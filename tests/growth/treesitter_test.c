// What a condition of a query costs when its match has four times as many nodes, counted as in
// `growth_test`: all the work of the colours, and the most that one call does.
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
#define LINE "// NOTE a\n"
#define LINE_BYTES (sizeof(LINE) - 1U)

typedef struct cost {
    uint64_t all;
    uint64_t most;   // Of one call.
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

static cost cost_of(const char *query, uint32_t comments, uint32_t steps) {
    static char text[((size_t)COMMENTS * TIMES * LINE_BYTES) + 1U];
    static app_memory memory;
    for (uint32_t at = 0; at < comments; at += 1)
        memcpy(&text[(size_t)at * LINE_BYTES], LINE, LINE_BYTES);
    const blk_allocator allocator = app_allocator(&memory);
    const blk_document_options options = {.size = sizeof(options),
        .allocator = allocator,
        .text = (const uint8_t *)text,
        .text_bytes = (uint64_t)comments * LINE_BYTES,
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
        .block_bytes = 16U << 20U,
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
        const uint64_t small = cost_of(query, COMMENTS, STEPS_MANY).all;
        const cost large = cost_of(query, COMMENTS * TIMES, STEPS_MANY);
        const uint64_t small_most = cost_of(query, COMMENTS, STEPS_FEW).most;
        const cost paused = cost_of(query, COMMENTS * TIMES, STEPS_FEW);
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

int main(void) {
    static const test_case cases[] = {
        TEST_CASE(conditions_of_a_long_match),
    };
    return test_run(cases, sizeof(cases) / sizeof(cases[0]));
}

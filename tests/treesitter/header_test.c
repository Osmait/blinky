// Every struct with a `size` that an app gives to the module of tree-sitter, and what it may not
// leave out.
#define BLK_UNSTABLE
#include "blinky.h"
#include "blinky_treesitter.h"

#include "api/header_rows.h"
#include "test.h"
#include "text/app.h"

#include <stddef.h>
#include <stdint.h>

static struct {
    app_memory memory;
    blk_allocator allocator;
    blk_ts_language *language;
    blk_ts_parse *parse;
} world;

static uint32_t value_of(void *context, const char *name, uint32_t name_bytes) {
    TEST_CHECK(context == NULL && name != NULL);
    return name_bytes;
}

static blk_ts_language_options language_options(void) {
    static const char query[] = "(comment) @comment";
    return (blk_ts_language_options){.size = sizeof(blk_ts_language_options),
        .query_bytes = sizeof(query) - 1U,
        .grammar = blk_ts_grammar_json(),
        .query = query,
        .value_of = value_of};
}

static blk_result language_give(void *made) {
    blk_ts_language *language = NULL;
    uint32_t error_byte = 0;
    return blk_ts_language_create(&world.allocator, made, &language, &error_byte);
}

static void open(void) {
    world.allocator = app_allocator(&world.memory);
    const blk_ts_language_options options = language_options();
    uint32_t error_byte = 0;
    TEST_CHECK(
        blk_ts_language_create(&world.allocator, &options, &world.language, &error_byte) == BLK_OK);
    const blk_ts_parse_options parse = {.size = sizeof(parse),
        .block_bytes = 1U << 20U,
        .stack_bytes = 1U << 18U,
        .tokens_max = 64,
        .steps_max = 1000};
    TEST_CHECK(
        blk_ts_parse_create(&world.allocator, world.language, &parse, &world.parse) == BLK_OK);
}

static void close(void) {
    blk_ts_parse_destroy(world.parse);
    blk_ts_language_destroy(world.language);
    TEST_CHECK(world.memory.alive == 0);
}

static const header_world module = {.header = "blinky_treesitter.h", .open = open, .close = close};

static blk_result parse_give(void *made) {
    blk_ts_parse *parse = NULL;
    return blk_ts_parse_create(&world.allocator, world.language, made, &parse);
}

static blk_result info_give(void *made) {
    return blk_ts_parse_info_get(world.parse, made);
}

static const header_struct structs[] = {
    {"blk_ts_language_create", "options", "blk_ts_language_options",
        sizeof(blk_ts_language_options), language_give},
    {"blk_ts_parse_create", "options", "blk_ts_parse_options", sizeof(blk_ts_parse_options),
        parse_give},
    {"blk_ts_parse_info_get", "info", "blk_ts_parse_info", sizeof(blk_ts_parse_info), info_give},
};

static void every_text_is_in_the_table(void) {
    header_pieces_check(&module, NULL, 0);
}

static void a_struct_of_another_version_is_refused_everywhere(void) {
    header_structs_check(&module, structs, sizeof(structs) / sizeof(structs[0]));
}

static void what_is_not_there_is_refused(void) {
    open();
    blk_ts_language_options options = language_options();
    options.grammar = NULL;
    TEST_CHECK(language_give(&options) == BLK_INVALID);
    options = language_options();
    options.value_of = NULL;
    TEST_CHECK(language_give(&options) == BLK_INVALID);
    options = language_options();
    options.query = NULL;
    TEST_CHECK(language_give(&options) == BLK_INVALID);
    close();
}

int main(void) {
    static const test_case cases[] = {TEST_CASE(every_text_is_in_the_table),
        TEST_CASE(a_struct_of_another_version_is_refused_everywhere),
        TEST_CASE(what_is_not_there_is_refused)};
    return test_run(cases, sizeof(cases) / sizeof(cases[0]));
}

// How long the colours take where a limit stops them, with texts that nobody would keep.
//
// Usage: limits_bench LINES
//
// The deep text has LINES lines, and then twice and four times as many: the time of each line has
// to be about the same. One process is one run. Five are needed, pinned to one core, while the
// computer does nothing else.
#define BLK_UNSTABLE
#include "blinky.h"

#include "blinky_grammars.h"
#include "report.h"
#include "test.h"
#include "text/app.h"

#include <stdbool.h>
#include <stddef.h>
#include <stdint.h>
#include <stdio.h>
#include <stdlib.h>
#include <string.h>

#define LINES_MAX (1U << 24U)
#define DEEP_LEVELS_MIN 20U
#define DEEP_LEVELS_MAX 60U
#define DEEP_LINE_BYTES 8U

static app_memory memory;

// JSON that opens and closes lists and objects by chance, and is always inside of many of them.
// Nearly every line ends in a state that no other one has.
static char *deep_text(uint32_t lines, uint64_t *size) {
    char *text = malloc((size_t)lines * DEEP_LINE_BYTES);
    TEST_CHECK(text != NULL);
    bool is_list[DEEP_LEVELS_MAX] = {false};
    uint32_t level = 0;
    uint64_t at = 0;
    test_random random = {.state = 7};
    for (uint32_t line = 0; line < lines; line += 1) {
        const uint32_t choice = test_random_next(&random) % 3U;
        const char *piece = "1,\n";
        if (level < DEEP_LEVELS_MIN || (choice == 0 && level < DEEP_LEVELS_MAX)) {
            is_list[level] = test_random_next(&random) % 2U == 0;
            piece = is_list[level] ? "[\n" : "{\"k\":\n";
            level += 1;
        } else if (choice == 1) {
            level -= 1;
            piece = is_list[level] ? "],\n" : "},\n";
        }
        TEST_CHECK(strlen(piece) <= DEEP_LINE_BYTES);
        for (; *piece != '\0'; piece += 1) {
            text[at] = *piece;
            at += 1;
        }
    }
    *size = at;
    return text;
}

static void bench_deep(const blk_allocator *allocator, uint32_t lines) {
    TEST_CHECK(lines > 0);
    static const report_about about = {.kind = "json", .state = "new"};
    uint64_t size = 0;
    char *text = deep_text(lines, &size);
    const blk_document_options options = {.size = sizeof(options),
        .allocator = *allocator,
        .text = (const uint8_t *)text,
        .text_bytes = size,
        .text_bytes_max = size + (UINT64_C(1) << 20U)};
    blk_document *document = NULL;
    TEST_CHECK(blk_document_create(&options, &document) == BLK_OK);
    const blk_grammar *grammar = blk_grammar_json();
    blk_languages *languages = NULL;
    TEST_CHECK(blk_languages_create(allocator, &grammar, 1, &languages) == BLK_OK);
    const blk_document_colours_options wanted = {.size = sizeof(wanted),
        .lines_max = lines + 2U,
        .allocator = *allocator,
        .languages = languages,
        .document = document};
    blk_document_colours *colours = NULL;
    TEST_CHECK(blk_document_colours_create(&wanted, &colours) == BLK_OK);
    const uint64_t start = report_now();
    TEST_CHECK(blk_document_colours_run(colours, UINT32_MAX) == 1);
    const uint64_t each = (report_now() - start) / lines;
    report_value(&about, "lines with more states than the limit", lines);
    report_value(&about, "nanoseconds for each of them", (double)each);
    blk_document_colours_destroy(colours);
    blk_languages_destroy(languages);
    TEST_CHECK(blk_document_destroy(document) == BLK_OK);
    free(text);
}

int main(int argc, char **argv) {
    TEST_CHECK(argc == 2);
    const uint32_t lines = (uint32_t)strtoul(argv[1], NULL, 10);
    TEST_CHECK(lines > 0);
    TEST_CHECK(lines <= LINES_MAX / 4U);
    const blk_allocator allocator = app_allocator(&memory);
    for (uint32_t times = 1; times <= 4U; times *= 2U) bench_deep(&allocator, lines * times);
    return 0;
}

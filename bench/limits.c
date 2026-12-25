// How long the colours take where a limit stops them, with texts that nobody would keep.
//
// Usage: limits_bench LINES LETTERS
//
// The deep text has LINES lines, and then twice and four times as many: the time of each line has
// to be about the same. Then come the lines of LETTERS letters that are slowest in each language,
// of the ones that repeat a piece. With 9,900, no line gets to the limit of its letters. The one
// with the most time is told, with its piece and whether it got its colours. One process is one
// run. Five are needed, pinned to one core, while the computer does nothing else.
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

// Lines of one piece again and again -------------------------------------------------------------

#define LETTERS_MAX 19000U
#define GRAMMARS_MAX 256U
#define NAME_BYTES 64U

// What opens a line, what it repeats, and what ends it.
typedef struct shape {
    const char *start;
    const char *piece;
    const char *end;
} shape;

static const shape shapes[] = {{"", "a", ""}, {"", "1", ""}, {"", " ", ""}, {"", "_", "!"},
    {"", "(", ""}, {"", "<", ""}, {"", "\\", ""}, {"", "a.", ""}, {"", "a::", ""}, {"", "a ", ""},
    {"", "1e", ""}, {"", "0x", ""}, {"", "*a* ", ""}, {"", "[a](", ""}, {"", "<a ", ""},
    {"", "a=\" ", ""}, {"", "'a'", ""}, {"", "${", ""}, {"x = \"", "a", "\";"}, {"x = \"", "a", ""},
    {"x = '", "a", "';"}, {"x = \"", "\\\"", "\";"}, {"key=", "a", ""}, {"key=", "1", ""},
    {"key = ", "a1", ""}, {"/*", "*", ""}, {"// ", "a", ""}, {"/", "a", "/"}, {"", "\"", ""},
    {"- ", "\"abc\" ", ""}};

typedef struct slowest {
    uint64_t time;
    uint32_t shape;
    uint32_t outcome;
} slowest;

static uint64_t shape_write(const shape *from, uint8_t *text, uint32_t letters) {
    uint64_t size = strlen(from->start);
    const uint64_t end = strlen(from->end);
    const uint64_t piece = strlen(from->piece);
    memcpy(text, from->start, (size_t)size);
    TEST_CHECK(size + piece + end <= letters);
    while (size + piece + end <= letters) {
        memcpy(&text[size], from->piece, (size_t)piece);
        size += piece;
    }
    memcpy(&text[size], from->end, (size_t)end);
    return size + end;
}

static slowest slowest_find(blk_lexer *lexer, uint32_t language, uint32_t letters) {
    static uint8_t text[LETTERS_MAX];
    static blk_token tokens[LETTERS_MAX + 1U];
    slowest found = {.time = 0};
    for (uint32_t index = 0; index < sizeof(shapes) / sizeof(shapes[0]); index += 1) {
        blk_line_colours line = {.size = sizeof(line),
            .text = text,
            .text_bytes = shape_write(&shapes[index], text, letters),
            .tokens = tokens,
            .tokens_max = LETTERS_MAX + 1U};
        blk_lexer_clear(lexer);
        TEST_CHECK(blk_lexer_start(lexer, language, &line.state) == BLK_OK);
        const uint64_t start = report_now();
        TEST_CHECK(blk_lexer_line(lexer, &line) == BLK_OK);
        const uint64_t time = report_now() - start;
        if (time <= found.time) continue;
        found = (slowest){.time = time, .shape = index, .outcome = line.outcome};
    }
    return found;
}

// The end of the types of a language, as `js`, or its number if a letter has no type.
static void language_name(blk_lexer *lexer, uint32_t language, char name[NAME_BYTES]) {
    blk_token token = {.start = 0};
    blk_line_colours line = {.size = sizeof(line),
        .text = (const uint8_t *)"a",
        .text_bytes = 1,
        .tokens = &token,
        .tokens_max = 1};
    blk_lexer_clear(lexer);
    TEST_CHECK(blk_lexer_start(lexer, language, &line.state) == BLK_OK);
    TEST_CHECK(blk_lexer_line(lexer, &line) == BLK_OK);
    const uint8_t *type = NULL;
    uint64_t size = 0;
    TEST_CHECK(blk_lexer_type(lexer, token.type, &type, &size) == BLK_OK);
    if (size == 0) (void)snprintf(name, NAME_BYTES, "language %u", language);
    if (size == 0) return;
    uint64_t start = size;
    while (start > 0 && type[start - 1U] != '.') start -= 1;
    const uint64_t count = size - start < NAME_BYTES ? size - start : NAME_BYTES - 1U;
    memcpy(name, &type[start], (size_t)count);
    name[count] = '\0';
}

static void bench_slowest(const blk_allocator *allocator, uint32_t letters) {
    const blk_grammar *grammars[GRAMMARS_MAX];
    const uint32_t count = blk_grammars_all(grammars, GRAMMARS_MAX);
    blk_languages *languages = NULL;
    TEST_CHECK(count > 0 && count <= GRAMMARS_MAX);
    TEST_CHECK(blk_languages_create(allocator, grammars, count, &languages) == BLK_OK);
    blk_lexer *lexer = NULL;
    TEST_CHECK(blk_lexer_create(allocator, languages, &lexer) == BLK_OK);
    for (uint32_t language = 0; language < count; language += 1) {
        char name[NAME_BYTES];
        char what[128];
        language_name(lexer, language, name);
        const slowest found = slowest_find(lexer, language, letters);
        const shape *worst = &shapes[found.shape];
        const bool is_good = found.outcome == BLK_COLOURS_GOOD;
        (void)snprintf(what, sizeof(what), "milliseconds of its slowest line, %s, %s%s...%s",
            is_good ? "with colours" : "without them", worst->start, worst->piece, worst->end);
        const report_about about = {.kind = name, .state = "new"};
        report_value(&about, what, (double)found.time / 1000000.0);
    }
    blk_lexer_destroy(lexer);
    blk_languages_destroy(languages);
}

int main(int argc, char **argv) {
    TEST_CHECK(argc == 3);
    const uint32_t lines = (uint32_t)strtoul(argv[1], NULL, 10);
    TEST_CHECK(lines > 0);
    TEST_CHECK(lines <= LINES_MAX / 4U);
    const uint32_t letters = (uint32_t)strtoul(argv[2], NULL, 10);
    TEST_CHECK(letters >= 20 && letters <= LETTERS_MAX);
    const blk_allocator allocator = app_allocator(&memory);
    for (uint32_t times = 1; times <= 4U; times *= 2U) bench_deep(&allocator, lines * times);
    bench_slowest(&allocator, letters);
    return 0;
}

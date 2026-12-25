// How long the colours of tree-sitter take after a key, and where they do not agree with Monarch
// about what is a comment and what is a string (G4.1 of PLAN.md).
//
// Usage: treesitter_bench LANGUAGE MIB FILE PERCENT
//
// The file is repeated up to that size, and PERCENT of the samples are taken. One process is one
// run. With 0 for PERCENT it only compares, with the file once, and writes the first places where
// they differ. The queries are the ones of `modules/treesitter/queries`.
#define BLK_UNSTABLE
#include "blinky_treesitter.h"

#include "api/convert.h"
#include "api/objects.h"
#include "blinky_grammars.h"
#include "language/given_tokens.h"
#include "report.h"
#include "test.h"
#include "text/app.h"
#include "text/marks.h"

#include <stdbool.h>
#include <stddef.h>
#include <stdint.h>
#include <stdio.h>
#include <stdlib.h>
#include <string.h>

#define MIB (1U << 20U)
#define QUERY_BYTES_MAX (64U << 10U)
#define TEXT_BYTES_MAX (UINT64_C(16) << 20U)
#define BLOCK_BYTES (UINT64_C(64) << 20U)
#define TOKENS_MAX (1U << 20U)
#define LINE_TOKENS_MAX 60000U
#define GRAMMARS_MAX 128U
#define STEPS 100U // In one call, as an app that wants to stop soon.
#define SAMPLES 1000U
#define CURSORS_MAX 10U
#define PLACES_SHOWN 12U

typedef enum class_of_letter {
    CLASS_OTHER = 0,
    CLASS_COMMENT,
    CLASS_STRING,
    CLASS_COUNT,
} class_of_letter;

typedef struct bench {
    report_about about;
    app_memory memory;
    char *text;
    uint32_t text_bytes;
    uint8_t *trees; // The class of each byte, for tree-sitter
    uint8_t *lines; // and for Monarch.
    blk_document *document;
    blk_ts_language *language;
    blk_ts_parse *parse;
    blk_given *given;
    uint64_t longest; // Of the calls of `blk_ts_parse_run` since the last key.
    test_random random;
} bench;

static const blk_ts_grammar *grammar_of(const char *name) {
    static const struct {
        const char *name;
        const blk_ts_grammar *(*grammar)(void);
    } all[] = {{"c", blk_ts_grammar_c}, {"cpp", blk_ts_grammar_cpp}, {"go", blk_ts_grammar_go},
        {"javascript", blk_ts_grammar_javascript}, {"json", blk_ts_grammar_json},
        {"python", blk_ts_grammar_python}, {"rust", blk_ts_grammar_rust},
        {"tsx", blk_ts_grammar_tsx}, {"typescript", blk_ts_grammar_typescript},
        {"zig", blk_ts_grammar_zig}};
    for (size_t index = 0; index < sizeof(all) / sizeof(all[0]); index += 1) {
        if (strcmp(all[index].name, name) == 0) return all[index].grammar();
    }
    TEST_CHECK(false);
    return NULL;
}

// What a name of a query is, by its first part.
static uint32_t value_of_name(void *context, const char *name, uint32_t name_bytes) {
    static const char *const strings[] = {"string", "character", "escape"};
    (void)context;
    const char *dot = memchr(name, '.', name_bytes);
    const size_t size = dot == NULL ? name_bytes : (size_t)(dot - name);
    if (size == strlen("comment") && memcmp(name, "comment", size) == 0) return CLASS_COMMENT;
    for (size_t index = 0; index < sizeof(strings) / sizeof(strings[0]); index += 1) {
        if (size != strlen(strings[index]) || memcmp(name, strings[index], size) != 0) continue;
        return CLASS_STRING;
    }
    return CLASS_OTHER;
}

static uint32_t file_read(const char *path, char *to, uint32_t to_bytes) {
    FILE *file = fopen(path, "rb");
    TEST_CHECK(file != NULL);
    const size_t bytes = fread(to, 1, to_bytes, file);
    TEST_CHECK(fclose(file) == 0);
    TEST_CHECK(bytes > 0 && bytes <= to_bytes);
    return (uint32_t)bytes;
}

// Up to the last whole line that fits, so that no letter is cut.
static void text_read(bench *self, const char *path, uint32_t size_bytes) {
    self->text = calloc(1, (size_t)size_bytes + 1U);
    TEST_CHECK(self->text != NULL);
    const uint32_t size = file_read(path, self->text, size_bytes);
    uint32_t end = size;
    if (self->about.size_mib > 0) {
        while (end < size_bytes) {
            const uint32_t more = size_bytes - end < size ? size_bytes - end : size;
            // The analyzer does not see that `end` never passes the size that was allocated.
            // NOLINTNEXTLINE(clang-analyzer-security.ArrayBound)
            (void)memcpy(&self->text[end], self->text, more);
            end += more;
        }
    }
    // NOLINTNEXTLINE(clang-analyzer-security.ArrayBound): the same one.
    while (end > 0 && self->text[end - 1U] != '\n') end -= 1;
    TEST_CHECK(end > 0 && end <= size_bytes);
    // NOLINTNEXTLINE(clang-analyzer-security.ArrayBound): the same one, with a byte more.
    self->text[end] = '\0';
    self->text_bytes = end;
}

static void bench_open(bench *self, const char *name) {
    static char query[QUERY_BYTES_MAX];
    char path[512];
    const int length = snprintf(path, sizeof(path), "%s/%s.scm", TEST_QUERIES_FOLDER, name);
    TEST_CHECK(length > 0 && (size_t)length < sizeof(path));
    const blk_allocator allocator = app_allocator(&self->memory);
    const blk_ts_language_options language = {.size = sizeof(language),
        .query_bytes = file_read(path, query, sizeof(query)),
        .grammar = grammar_of(name),
        .query = query,
        .value_of = value_of_name};
    uint32_t error_byte = 0;
    TEST_CHECK(
        blk_ts_language_create(&allocator, &language, &self->language, &error_byte) == BLK_OK);
    const blk_document_options document = {.size = sizeof(document),
        .allocator = allocator,
        .text = (const uint8_t *)self->text,
        .text_bytes = self->text_bytes,
        .text_bytes_max = TEXT_BYTES_MAX};
    TEST_CHECK(blk_document_create(&document, &self->document) == BLK_OK);
    const blk_ts_parse_options parse = {.size = sizeof(parse),
        .block_bytes = BLOCK_BYTES,
        .stack_bytes = UINT64_C(256) << 10U,
        .tokens_max = TOKENS_MAX / 8U,
        .steps_max = UINT64_MAX};
    TEST_CHECK(blk_ts_parse_create(&allocator, self->language, &parse, &self->parse) == BLK_OK);
    TEST_CHECK(blk_given_create(&allocator, self->document, TOKENS_MAX, BLK_GIVEN_KEEPS_LINES,
                   &self->given) == BLK_OK);
}

static void bench_close(bench *self) {
    blk_given_destroy(self->given);
    blk_ts_parse_destroy(self->parse);
    blk_ts_language_destroy(self->language);
    TEST_CHECK(blk_document_destroy(self->document) == BLK_OK);
    TEST_CHECK(self->memory.alive == 0);
    free(self->text);
    free(self->trees);
    free(self->lines);
}

// Until its colours are the ones of the text. False if it did not fit.
static bool colours_bring(bench *self) {
    TEST_CHECK(blk_ts_parse_begin(self->parse, self->document, 0) == BLK_OK);
    self->longest = 0;
    for (;;) {
        const uint64_t start = report_now();
        const uint32_t state = blk_ts_parse_run(self->parse, STEPS);
        const uint64_t time = report_now() - start;
        if (time > self->longest) self->longest = time;
        if (state == BLK_TS_END) return true;
        if (state == BLK_TS_FULL) return false;
        if (state != BLK_TS_ANSWER) continue;
        uint32_t left_out = 0;
        TEST_CHECK(blk_ts_parse_publish(self->parse, self->given, &left_out) == BLK_OK);
        TEST_CHECK(left_out == 0);
    }
}

// A key and what the app does inside of it, which is apart from what another thread does later.
static uint64_t edits_make(bench *self, const blk_edit *edits, uint32_t count) {
    blk_snapshot *before = NULL;
    TEST_CHECK(blk_snapshot_take(self->document, &before) == BLK_OK);
    const blk_command command = {.size = sizeof(command), .edits = edits, .count = count};
    TEST_CHECK(blk_document_edit(self->document, &command, NULL) == BLK_OK);
    const uint64_t from = report_now();
    blk_ts_parse_edited(self->parse, self->document, blk_snapshot_text(before));
    const uint64_t time = report_now() - from;
    blk_snapshot_release(before);
    return time;
}

static uint64_t key_make(bench *self, uint32_t start, uint32_t end, const char *text) {
    const blk_edit edit = {
        .start = start, .end = end, .text = (const uint8_t *)text, .text_bytes = strlen(text)};
    return edits_make(self, &edit, 1);
}

static void bench_keys(bench *self, const char *key, uint32_t samples) {
    static uint64_t inside[SAMPLES];
    static uint64_t longest[SAMPLES];
    TEST_CHECK(samples <= SAMPLES);
    char name[64];
    for (uint32_t index = 0; index < samples; index += 1) {
        uint32_t place = test_random_next(&self->random) % self->text_bytes;
        blk_place found;
        while (blk_text_place(blk_document_text(self->document), place, &found) != BLK_OK) {
            place -= 1;
        }
        inside[index] = key_make(self, place, place, key);
        const uint64_t start = report_now();
        TEST_CHECK(colours_bring(self));
        report_add(report_now() - start);
        longest[index] = self->longest;
        (void)key_make(self, place, place + (uint32_t)strlen(key), "");
        TEST_CHECK(colours_bring(self));
    }
    const char *shown = strcmp(key, "/*") == 0 ? key : "a letter";
    (void)snprintf(name, sizeof(name), "up to date after %s", shown);
    report_times(&self->about, name);
    for (uint32_t index = 0; index < samples; index += 1) report_add(longest[index]);
    (void)snprintf(name, sizeof(name), "the longest call after %s", shown);
    report_times(&self->about, name);
    for (uint32_t index = 0; index < samples; index += 1) report_add(inside[index]);
    (void)snprintf(name, sizeof(name), "inside of the key, %s", shown);
    report_times(&self->about, name);
}

// A blank at the end of a line changes no colour. With several cursors, from the first tenth of the
// text to the last one.
static void bench_cursors(bench *self, uint32_t cursors, uint32_t samples) {
    static uint64_t inside[SAMPLES];
    char name[64];
    TEST_CHECK(cursors > 0 && cursors <= CURSORS_MAX);
    TEST_CHECK(samples <= SAMPLES);
    for (uint32_t sample = 0; sample < samples; sample += 1) {
        blk_edit edits[CURSORS_MAX];
        const blk_text *text = blk_document_text(self->document);
        const uint64_t lines = blk_text_end(text).line;
        const uint64_t apart = cursors > 1U ? (lines * 8U) / (UINT64_C(10) * (cursors - 1U)) : 0;
        for (uint32_t index = 0; index < cursors; index += 1) {
            uint64_t start = 0;
            uint64_t end = 0;
            const uint64_t line = (lines / 10U) + (index * apart) + sample;
            TEST_CHECK(blk_text_line(text, line, &start, &end) == BLK_OK);
            edits[index] = (blk_edit){
                .start = end, .end = end, .text = (const uint8_t *)" ", .text_bytes = 1};
        }
        inside[sample] = edits_make(self, edits, cursors);
        const uint64_t start = report_now();
        TEST_CHECK(colours_bring(self));
        report_add(report_now() - start);
    }
    (void)snprintf(name, sizeof(name), "up to date after a blank, cursors: %u", cursors);
    report_times(&self->about, name);
    for (uint32_t sample = 0; sample < samples; sample += 1) report_add(inside[sample]);
    (void)snprintf(name, sizeof(name), "inside of the key, cursors: %u", cursors);
    report_times(&self->about, name);
}

// Where they do not agree -------------------------------------------------------------------------

static void trees_read(bench *self) {
    const bk_given *inside = bk_api_given(self->given, bk_api_document(self->document));
    TEST_CHECK(inside != NULL);
    bk_given_walk walk = bk_given_search(
        inside, (bk_mark_range){.start = 0, .end = self->text_bytes});
    bk_given_token token;
    while (bk_given_next(inside, &walk, &token)) {
        TEST_CHECK(token.value < CLASS_COUNT);
        TEST_CHECK(token.end <= self->text_bytes);
        memset(&self->trees[token.start], (int)token.value, token.end - token.start);
    }
}

static class_of_letter class_of_type(const blk_lexer *lexer, uint32_t type) {
    static char text[256];
    const uint8_t *name = NULL;
    uint64_t name_bytes = 0;
    TEST_CHECK(blk_lexer_type(lexer, type, &name, &name_bytes) == BLK_OK);
    TEST_CHECK(name_bytes < sizeof(text));
    if (name_bytes > 0) memcpy(text, name, (size_t)name_bytes);
    text[name_bytes] = '\0';
    // By how it starts: the word `string` of Go is a `keyword.string`.
    if (strncmp(text, "comment", strlen("comment")) == 0) return CLASS_COMMENT;
    const bool is_string = strncmp(text, "string", strlen("string")) == 0 ||
                           strncmp(text, "regexp", strlen("regexp")) == 0;
    return is_string ? CLASS_STRING : CLASS_OTHER;
}

// False if Monarch does not have the language.
static bool lines_read(bench *self, const char *name) {
    static blk_token tokens[LINE_TOKENS_MAX];
    const blk_allocator allocator = app_allocator(&self->memory);
    const blk_grammar *grammars[GRAMMARS_MAX];
    const uint32_t count = blk_grammars_all(grammars, GRAMMARS_MAX);
    TEST_CHECK(count <= GRAMMARS_MAX);
    blk_languages *languages = NULL;
    TEST_CHECK(blk_languages_create(&allocator, grammars, count, &languages) == BLK_OK);
    uint32_t language = 0;
    const char *own = strcmp(name, "tsx") == 0 ? "typescript" : name;
    if (blk_language_find(languages, (const uint8_t *)own, strlen(own), &language) != BLK_OK) {
        blk_languages_destroy(languages);
        return false;
    }
    blk_lexer *lexer = NULL;
    TEST_CHECK(blk_lexer_create(&allocator, languages, &lexer) == BLK_OK);
    blk_line_colours colours = {.size = sizeof(colours), .tokens = tokens};
    colours.tokens_max = LINE_TOKENS_MAX;
    TEST_CHECK(blk_lexer_start(lexer, language, &colours.state) == BLK_OK);
    uint32_t start = 0;
    while (start < self->text_bytes) {
        const char *end = memchr(&self->text[start], '\n', self->text_bytes - start);
        TEST_CHECK(end != NULL);
        const uint32_t size = (uint32_t)(end - &self->text[start]);
        colours.text = (const uint8_t *)&self->text[start];
        colours.text_bytes = size;
        TEST_CHECK(blk_lexer_line(lexer, &colours) == BLK_OK);
        for (uint32_t index = 0; index < colours.tokens_count; index += 1) {
            const uint32_t from = tokens[index].start;
            const uint32_t to = index + 1U < colours.tokens_count ? tokens[index + 1U].start : size;
            const class_of_letter found = class_of_type(lexer, tokens[index].type);
            memset(&self->lines[start + from], (int)found, to - from);
        }
        start += size + 1U;
    }
    blk_lexer_destroy(lexer);
    blk_languages_destroy(languages);
    return true;
}

static void place_show(const bench *self, uint32_t at) {
    static const char *const names[] = {"code", "a comment", "a string"};
    uint32_t start = at;
    uint32_t line = 1;
    while (start > 0 && self->text[start - 1U] != '\n') start -= 1;
    for (uint32_t index = 0; index < start; index += 1) line += self->text[index] == '\n' ? 1U : 0U;
    const char *end = strchr(&self->text[start], '\n');
    TEST_CHECK(end != NULL);
    const int size = (int)(end - &self->text[start]);
    (void)printf("place\t%s\t%u:%u\t%s for tree-sitter, %s for Monarch\t%.*s\n", self->about.kind,
        line, at - start + 1U, names[self->trees[at]], names[self->lines[at]],
        size < 100 ? size : 100, &self->text[start]);
}

static void bench_agreement(bench *self, const char *name) {
    self->trees = calloc(self->text_bytes, 1);
    self->lines = calloc(self->text_bytes, 1);
    TEST_CHECK(self->trees != NULL);
    TEST_CHECK(self->lines != NULL);
    trees_read(self);
    if (!lines_read(self, name)) {
        (void)printf("place\t%s\tMonarch does not have it\n", name);
        return;
    }
    uint32_t counts[CLASS_COUNT][CLASS_COUNT] = {{0}};
    uint32_t shown = 0;
    bool was_same = true;
    for (uint32_t at = 0; at < self->text_bytes; at += 1) {
        const char letter = self->text[at];
        if (letter == ' ' || letter == '\t' || letter == '\n' || letter == '\r') continue;
        counts[self->trees[at]][self->lines[at]] += 1;
        const bool is_same = self->trees[at] == self->lines[at];
        if (!is_same && was_same && shown < PLACES_SHOWN) {
            place_show(self, at);
            shown += 1;
        }
        was_same = is_same;
    }
    static const char *const names[CLASS_COUNT] = {"code", "comment", "string"};
    for (uint32_t tree = 0; tree < CLASS_COUNT; tree += 1) {
        for (uint32_t line = 0; line < CLASS_COUNT; line += 1) {
            char text[64];
            (void)snprintf(text, sizeof(text), "%s and %s in Monarch", names[tree], names[line]);
            report_value(&self->about, text, counts[tree][line]);
        }
    }
}

int main(int argc, char **argv) {
    if (argc != 5) {
        (void)fprintf(stderr, "usage: treesitter_bench LANGUAGE MIB FILE PERCENT\n");
        return 1;
    }
    static bench self;
    const uint32_t size_mib = (uint32_t)strtoul(argv[2], NULL, 10);
    const uint32_t percent = (uint32_t)strtoul(argv[4], NULL, 10);
    TEST_CHECK(size_mib < TEXT_BYTES_MAX / MIB);
    TEST_CHECK(percent <= 100);
    self.about = (report_about){.kind = argv[1], .size_mib = size_mib, .state = "new"};
    self.random = (test_random){.state = 7};
    text_read(&self, argv[3], size_mib == 0 ? MIB : size_mib * MIB);
    bench_open(&self, argv[1]);
    const uint64_t start = report_now();
    if (!colours_bring(&self)) {
        (void)printf("value\t%s\t%u\tnew\tit does not fit\t1\n", argv[1], size_mib);
        bench_close(&self);
        return 0;
    }
    report_value(&self.about, "ms until the first colours are all there",
        (double)(report_now() - start) / 1e6);
    blk_ts_parse_info info = {.size = sizeof(info)};
    TEST_CHECK(blk_ts_parse_info_get(self.parse, &info) == BLK_OK);
    report_value(&self.about, "MiB of the block at the most", (double)info.block_bytes_peak / MIB);
    if (percent == 0) {
        bench_agreement(&self, argv[1]);
    } else {
        bench_keys(&self, "x", ((SAMPLES * percent) + 99U) / 100U);
        bench_keys(&self, "/*", ((SAMPLES * percent) + 999U) / 1000U);
        bench_cursors(&self, 1, ((SAMPLES * percent) + 999U) / 1000U);
        bench_cursors(&self, 2, ((SAMPLES * percent) + 999U) / 1000U);
        bench_cursors(&self, 10, ((SAMPLES * percent) + 999U) / 1000U);
    }
    bench_close(&self);
    return 0;
}

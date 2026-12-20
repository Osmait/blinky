// How fast Monarch colours a whole file, and one line, with the protocol of section 10 of PLAN.md.
//
// Usage: colour_bench LANGUAGE MIB FILE
//
// The file is repeated up to that size. One process is one run. Five are needed, pinned to one
// core, while the computer does nothing else. `docs/benchmarks/` has the results.
#include "blinky.h"

#include "base/utf8.h"
#include "report.h"
#include "rules/colours.h"
#include "rules/grammar.h"
#include "rules/lexer.h"
#include "rules/lexer_line.h"
#include "test.h"
#include "text/app.h"

#include <stdbool.h>
#include <stdint.h>
#include <stdio.h>
#include <stdlib.h>
#include <string.h>

#define MIB (1U << 20U)
#define TOKENS_MAX 60000U
#define OUTCOMES 5U
#define SHORT_LINE_UNITS 1000U

typedef struct bench {
    report_about about;
    uint8_t *text;
    uint32_t size_bytes;
    uint32_t lines;
    uint32_t language;
    uint32_t *states; // One before each line: what a file has to keep.
    bk_lexer lexer;
} bench;

typedef struct line_place {
    uint32_t start;
    uint32_t end;
} line_place;

static void text_read(bench *self, const char *path, uint32_t size_bytes) {
    FILE *file = fopen(path, "rb");
    TEST_CHECK(file != NULL);
    self->text = malloc(size_bytes);
    TEST_CHECK(self->text != NULL);
    const uint32_t size = (uint32_t)fread(self->text, 1, size_bytes, file);
    TEST_CHECK(size > 0);
    TEST_CHECK(size <= size_bytes);
    TEST_CHECK(fclose(file) == 0);
    for (uint32_t at = size; at < size_bytes; at += size) {
        (void)memcpy(&self->text[at], self->text, at + size <= size_bytes ? size : size_bytes - at);
    }
    self->size_bytes = size_bytes;
    for (uint32_t at = 0; at < size_bytes; at += 1) self->lines += self->text[at] == '\n' ? 1U : 0U;
    self->states = calloc((size_t)self->lines + 1U, sizeof(uint32_t));
    TEST_CHECK(self->states != NULL);
}

static bool line_next(const bench *self, line_place *place) {
    if (place->start >= self->size_bytes) return false;
    const uint32_t left = self->size_bytes - place->start;
    const uint8_t *end = memchr(&self->text[place->start], '\n', left);
    place->end = end == NULL ? self->size_bytes : (uint32_t)(end - self->text);
    return true;
}

static uint32_t line_colour(bench *self, const line_place *place, uint32_t state, uint32_t *count) {
    static blk_token tokens[TOKENS_MAX];
    bk_line_colours colours = {.tokens = tokens, .tokens_max = TOKENS_MAX};
    const bk_line_text line = {.text = &self->text[place->start],
        .size_bytes = place->end - place->start,
        .has_newline = true};
    bk_lexer_colour(&self->lexer, self->language, state, &line, &colours);
    TEST_CHECK((uint32_t)colours.outcome < OUTCOMES);
    count[colours.outcome] += 1;
    return colours.state;
}

static void bench_whole(bench *self, const char *name) {
    uint32_t count[OUTCOMES] = {0};
    line_place place = {.start = 0};
    uint32_t index = 0;
    uint32_t state = bk_lexer_start(&self->lexer, self->language);
    const uint64_t start = report_now();
    while (line_next(self, &place)) {
        self->states[index] = state;
        state = line_colour(self, &place, state, count);
        index += 1;
        place.start = place.end + 1U;
    }
    const double seconds = (double)(report_now() - start) / 1e9;
    report_value(&self->about, name, (double)self->size_bytes / MIB / seconds);
    report_value(&self->about, "seconds", seconds);
    report_value(&self->about, "lines without colours", index - count[BK_LINE_GOOD]);
    report_value(&self->about, "lines over the limit of steps", count[BK_LINE_SLOW]);
    report_value(&self->about, "lines with a full table", count[BK_LINE_FULL]);
}

// Each line from the state that was saved before it, as after a key.
static void bench_lines(bench *self) {
    uint32_t count[OUTCOMES] = {0};
    const uint32_t step = (self->lines / (REPORT_SAMPLES_MAX - 1U)) + 1U;
    line_place place = {.start = 0};
    uint32_t index = 0;
    while (line_next(self, &place)) {
        const uint32_t size = place.end - place.start;
        const bool is_short = bk_utf8_count(&self->text[place.start], size).units <=
                              SHORT_LINE_UNITS;
        if (index % step == 0 && is_short) {
            const uint64_t start = report_now();
            (void)line_colour(self, &place, self->states[index], count);
            report_add(report_now() - start);
        }
        index += 1;
        place.start = place.end + 1U;
    }
    report_times(&self->about, "line of up to 1,000 letters");
}

int main(int argc, char **argv) {
    TEST_CHECK(argc == 4);
    const uint32_t size_mib = (uint32_t)strtoul(argv[2], NULL, 10);
    TEST_CHECK(size_mib > 0);
    TEST_CHECK(size_mib <= 1024);
    static bench self;
    self.about = (report_about){.kind = argv[1], .size_mib = size_mib, .state = "new"};
    text_read(&self, argv[3], size_mib * MIB);
    static app_memory memory;
    bk_languages *languages = colours_languages(&memory);
    self.language = colours_language(languages, argv[1]);
    const bk_lexer_limits limits = bk_lexer_limits_usual();
    colours_lexer(languages, &limits, 0, &self.lexer);
    const uint32_t allocations = memory.allocations;
    bench_whole(&self, "MiB per second, the first time");
    self.about.state = "again";
    bench_whole(&self, "MiB per second");
    bench_lines(&self);
    report_value(&self.about, "states / text",
        (double)(self.lines + 1U) * sizeof(uint32_t) / self.size_bytes);
    report_value(&self.about, "allocations after creation", memory.allocations - allocations);
    bk_languages_destroy(languages);
    free(self.states);
    free(self.text);
    return 0;
}

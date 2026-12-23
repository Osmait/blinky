// How long it takes to find the patterns of `docs/budgets/find.md` in a file, and the longest call.
// `oracle/speed/find.mjs` measures the same with V8, and writes the file.
//
// Usage: find_bench FILE ROUNDS
#include "features/find.h"
#include "base/result.h"
#include "report.h"
#include "rules/pattern.h"
#include "rules/pattern_parse.h"
#include "rules/workshop.h"
#include "test.h"
#include "text/app.h"
#include "text/document.h"
#include "text/reader.h"
#include "text/search.h"

#include <stdbool.h>
#include <stddef.h>
#include <stdint.h>
#include <stdio.h>
#include <stdlib.h>
#include <string.h>

#define MIB ((size_t)1024 * 1024)
#define TEXT_BYTES_MAX (256U * MIB)
// Between two of them the app can do something else.
#define CALL_STEPS 10000U
// A hostile pattern would take hours in a whole file.
#define HOSTILE_CALLS_MAX 2000U

typedef struct bench {
    workshop *shop;
    bk_reader reader;
    uint32_t size_bytes;
    uint32_t rounds;
} bench;

typedef struct outcome {
    uint32_t matches;
    uint32_t lines_left;
    uint64_t total;
    uint64_t longest; // Of one call.
} outcome;

static outcome bench_round(const bench *self, const bk_pattern *pattern, bool times_calls) {
    static bk_finder finder;
    outcome result = {.matches = 0};
    const bk_finder_options options = {
        .pattern = pattern, .room = &self->shop->room, .text_end = {self->size_bytes}};
    const uint64_t start = report_now();
    bk_finder_open(&finder, &self->reader, &options);
    bk_search_state state = BK_SEARCH_MORE;
    while (state != BK_SEARCH_END) {
        bk_match match;
        const uint64_t before = times_calls ? report_now() : 0;
        state = bk_finder_next(&finder, CALL_STEPS, &match);
        const uint64_t spent = times_calls ? report_now() - before : 0;
        if (spent > result.longest) result.longest = spent;
        result.matches += state == BK_SEARCH_FOUND ? 1U : 0U;
    }
    result.total = report_now() - start;
    result.lines_left = finder.lines_left;
    return result;
}

// Only the longest call matters, and not where it ends.
static void bench_hostile(const bench *self, const char *source) {
    static bk_finder finder;
    bk_pattern pattern;
    const bk_pattern_error error = bk_find_compile(
        &self->shop->shop, (const uint8_t *)source, (uint32_t)strlen(source), false, &pattern);
    TEST_CHECK(error == BK_PATTERN_GOOD);
    uint64_t longest = UINT64_MAX;
    for (uint32_t round = 0; round < self->rounds; round += 1) {
        const bk_finder_options options = {
            .pattern = &pattern, .room = &self->shop->room, .text_end = {self->size_bytes}};
        bk_finder_open(&finder, &self->reader, &options);
        uint64_t longest_now = 0;
        bk_search_state state = BK_SEARCH_MORE;
        for (uint32_t call = 0; call < HOSTILE_CALLS_MAX && state != BK_SEARCH_END; call += 1) {
            bk_match match;
            const uint64_t before = report_now();
            state = bk_finder_next(&finder, CALL_STEPS, &match);
            const uint64_t spent = report_now() - before;
            if (spent > longest_now) longest_now = spent;
        }
        if (longest_now < longest) longest = longest_now;
    }
    (void)printf("%-26s longest call %4.0f us  %u lines left\n", source, (double)longest / 1e3,
        finder.lines_left);
}

static void bench_pattern(const bench *self, const char *source, bool ignores_case) {
    bk_pattern pattern;
    const bk_pattern_error error = bk_find_compile(&self->shop->shop, (const uint8_t *)source,
        (uint32_t)strlen(source), ignores_case, &pattern);
    TEST_CHECK(error == BK_PATTERN_GOOD);
    uint64_t best = UINT64_MAX;
    uint64_t longest = 0;
    for (uint32_t round = 0; round < self->rounds; round += 1) {
        const outcome fast = bench_round(self, &pattern, false);
        if (fast.total < best) best = fast.total;
        const outcome calls = bench_round(self, &pattern, true);
        if (round == 0 || calls.longest < longest) longest = calls.longest;
        if (round + 1U < self->rounds) continue;
        const double mib = (double)self->size_bytes / MIB;
        (void)printf("%-22s %-2s %8u matches %6.0f MiB/s  longest call %4.0f us  %u lines left\n",
            source, ignores_case ? "i" : "", fast.matches, mib / ((double)best / 1e9),
            (double)longest / 1e3, fast.lines_left);
    }
}

int main(int argc, char **argv) {
    TEST_CHECK(argc == 3);
    static app_memory memory;
    static bench self;
    FILE *file = fopen(argv[1], "rb");
    TEST_CHECK(file != NULL);
    char *text = malloc(TEXT_BYTES_MAX);
    TEST_CHECK(text != NULL);
    self.size_bytes = (uint32_t)fread(text, 1, TEXT_BYTES_MAX - 1U, file);
    text[self.size_bytes] = '\0';
    TEST_CHECK(fclose(file) == 0);
    TEST_CHECK(self.size_bytes > 0);
    self.rounds = (uint32_t)strtoul(argv[2], NULL, 10);
    TEST_CHECK(self.rounds > 0);
    bk_document *document = app_document(&memory, text, self.size_bytes + (uint32_t)MIB);
    free(text);
    self.reader = bk_document_reader(document);
    self.shop = workshop_open();
    const uint32_t allocations = memory.allocations;
    static const char *const patterns[] = {"getLineContent", "function\\s+\\w+\\(",
        "\\bconst\\b.*=>", "[A-Z]\\w+Service", "\\d+", "(\\w+)\\s*=\\s*\\1\\b", "\\w+$",
        "^\\s*//.*$", "zzz[a-z]+q"};
    for (uint32_t index = 0; index < sizeof(patterns) / sizeof(patterns[0]); index += 1) {
        bench_pattern(&self, patterns[index], false);
    }
    bench_pattern(&self, "todo|fixme", true);
    bench_hostile(&self, "(?:\\w*)*!");
    bench_hostile(&self, "(\\w?)(?:\\w+)+(?:\\w+)+\\1#");
    TEST_CHECK(memory.allocations == allocations);
    TEST_CHECK(bk_document_destroy(document) == BK_OK);
    return 0;
}

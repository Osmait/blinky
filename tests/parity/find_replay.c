// Compares what is found with a pattern with what Monaco answered. `oracle/find.mjs` wrote it, and
// says there how the file is.
//
// Usage: find_replay [FILE]
#include "base/units.h"
#include "features/find.h"
#include "json.h"
#include "rules/pattern.h"
#include "rules/pattern_match.h"
#include "rules/pattern_parse.h"
#include "rules/pieces.h"
#include "rules/workshop.h"
#include "test.h"
#include "text/search.h"

#include <stdbool.h>
#include <stddef.h>
#include <stdint.h>
#include <stdio.h>
#include <string.h>

#define FILE_NAME TEST_PARITY_FOLDER "/recorded/find.jsonl"
#define NODES_MAX (1U << 16U)
#define SOURCE_BYTES_MAX 4096U
#define CALLS_MAX 10000000U

static const char *file_name = FILE_NAME;

typedef struct played {
    const json *record;
    workshop *shop;
    test_random random;
    bk_finder find;
    bk_pattern pattern;
    bk_pattern_text put; // Where the text is in the document.
    char text[PIECES_TEXT_BYTES_MAX];
    uint32_t size;
    char separators[64];
    uint32_t separators_bytes;
    bool has_separators;
    bk_word_ends ends;
    uint32_t runs;
    uint32_t matches;
    uint32_t unknown;
    uint32_t left; // Runs that left some line behind.
    uint32_t wrong;
} played;

static uint32_t number_read(const json *record, uint32_t node) {
    int64_t value = 0;
    TEST_CHECK(json_integer(record, node, &value));
    TEST_CHECK(value >= 0);
    return (uint32_t)value;
}

static bool flag_read(const json *record, const char *key) {
    const uint32_t node = json_member(record, 0, key);
    TEST_CHECK(node != JSON_NONE);
    TEST_CHECK(record->nodes[node].kind == JSON_TRUE || record->nodes[node].kind == JSON_FALSE);
    return record->nodes[node].kind == JSON_TRUE;
}

static uint32_t line_before(const played *self, uint32_t at) {
    while (at > 0 && self->text[at - 1U] != '\n') at -= 1;
    return at;
}

// A search from a place, in the part of the text that the pattern sees.
static void find_open(played *self, uint32_t text_start, uint32_t text_end, uint32_t start) {
    const uint32_t before = self->put.pieces_start;
    self->ends = bk_word_ends_of((const uint8_t *)self->separators, self->separators_bytes);
    const bk_finder_options options = {
        .pattern = &self->pattern,
        .room = &self->shop->room,
        .ends = self->has_separators ? &self->ends : NULL,
        .text_start = {before + text_start},
        .text_end = {before + text_end},
        .start = {before + start},
    };
    bk_finder_open(&self->find, self->put.pieces, &options);
}

// The next match, in calls of any size.
static bool find_go(played *self, bk_match *match) {
    bk_search_state state = BK_SEARCH_MORE;
    for (uint32_t call = 0; call < CALLS_MAX && state == BK_SEARCH_MORE; call += 1) {
        const uint32_t steps = 1U + (test_random_next(&self->random) % 300U);
        state = bk_finder_next(&self->find, steps, match);
    }
    TEST_CHECK(state != BK_SEARCH_MORE);
    return state == BK_SEARCH_FOUND;
}

static bool match_is_equal(const played *self, uint32_t node, const bk_match *match) {
    const json *record = self->record;
    const uint32_t before = self->put.pieces_start;
    if (match->start.at - before != number_read(record, json_item(record, node, 0))) return false;
    if (match->end.at - before != number_read(record, json_item(record, node, 1))) return false;
    const uint32_t groups = json_item(record, node, 2);
    if (record->nodes[groups].count != self->pattern.groups) return false;
    uint32_t group = groups + 1U;
    for (uint32_t index = 0; index < self->pattern.groups; index += 1) {
        static char expected[PIECES_TEXT_BYTES_MAX];
        bk_match found;
        const bool is_there = bk_finder_group(&self->find, index, &found);
        if (is_there != !(record->nodes[group].kind == JSON_NULL)) return false;
        if (is_there) {
            const uint32_t size = json_text(record, group, expected, sizeof(expected));
            if (size != found.end.at - found.start.at) return false;
            if (memcmp(expected, &self->text[found.start.at - before], size) != 0) return false;
        }
        group = record->nodes[group].next;
    }
    return true;
}

static void run_play(played *self, uint32_t run) {
    const json *record = self->record;
    const uint32_t next = json_member(record, run, "next");
    const bool is_next = next != JSON_NONE;
    const bool is_by_lines = (self->pattern.flags & BK_PATTERN_LINE_BY_LINE) != 0;
    if (is_next) {
        const uint32_t start = number_read(record, next);
        // Over many lines, Monaco does not see the ones before.
        find_open(self, is_by_lines ? 0 : line_before(self, start), self->size, start);
    } else {
        const uint32_t start = number_read(record, json_member(record, run, "start"));
        find_open(self, start, number_read(record, json_member(record, run, "end")), start);
    }
    const uint32_t matches = json_member(record, run, "matches");
    uint32_t match = matches + 1U;
    bool is_equal = true;
    uint32_t left = 0;
    for (uint32_t at = 0; is_equal && at < record->nodes[matches].count; at += 1) {
        bk_match found = {.start = {0}};
        bool is_found = find_go(self, &found);
        if (!is_found && is_next) {
            left += self->find.lines_left;
            find_open(self, 0, self->size, 0); // Again from the top.
            is_found = find_go(self, &found);
        }
        is_equal = is_found && match_is_equal(self, match, &found);
        match = record->nodes[match].next;
        self->matches += 1;
    }
    bk_match extra;
    if (is_equal && !is_next) is_equal = !find_go(self, &extra);
    if (is_equal && is_next && record->nodes[matches].count == 0) {
        is_equal = !find_go(self, &extra);
    }
    self->runs += 1;
    left += self->find.lines_left;
    self->left += left > 0 ? 1U : 0U;
    if (is_equal || left > 0) return;
    self->wrong += 1;
    if (self->wrong > 10U) return;
    (void)printf("run %u of %.*s\n", run, (int32_t)record->text_bytes, record->text);
}

static void record_play(played *self) {
    const json *record = self->record;
    char source[SOURCE_BYTES_MAX];
    self->size = json_text(record, json_member(record, 0, "text"), self->text, sizeof(self->text));
    const uint32_t source_bytes = json_text(
        record, json_member(record, 0, "pattern"), source, sizeof(source));
    TEST_CHECK(self->size <= sizeof(self->text));
    TEST_CHECK(source_bytes <= sizeof(source));
    const uint32_t words = json_member(record, 0, "words");
    self->has_separators = !(record->nodes[words].kind == JSON_NULL);
    self->separators_bytes = 0;
    if (self->has_separators) {
        self->separators_bytes = json_text(
            record, words, self->separators, sizeof(self->separators));
    }
    const bool ignores_case = !flag_read(record, "case");
    const bool is_good = flag_read(record, "good");
    const bk_pattern_error error = bk_find_compile(
        &self->shop->shop, (const uint8_t *)source, source_bytes, ignores_case, &self->pattern);
    if (error == BK_PATTERN_UNKNOWN || error == BK_PATTERN_TOO_LARGE) {
        self->unknown += 1;
        return;
    }
    const bool is_expected = is_good && source_bytes > 0;
    if ((error == BK_PATTERN_GOOD) != is_expected) {
        self->wrong += 1;
        (void)printf("taken %d: %.*s\n", error == BK_PATTERN_GOOD, (int32_t)record->text_bytes,
            record->text);
        return;
    }
    if (!is_expected) return;
    const uint32_t letters = 1U + (test_random_next(&self->random) % 12U);
    TEST_CHECK(pieces_put((const uint8_t *)self->text, self->size, letters, &self->put));
    const uint32_t runs = json_member(record, 0, "runs");
    uint32_t run = runs + 1U;
    for (uint32_t at = 0; at < record->nodes[runs].count; at += 1) {
        run_play(self, run);
        run = record->nodes[run].next;
    }
}

static void as_in_monaco(void) {
    static char line[1U << 18U];
    static json_node nodes[NODES_MAX];
    static played self = {.random = {.state = 7}};
    self.shop = workshop_open();
    FILE *file = fopen(file_name, "rb");
    TEST_CHECK(file != NULL);
    uint32_t records = 0;
    while (fgets(line, sizeof(line), file) != NULL) {
        const size_t size = strlen(line);
        TEST_CHECK(line[size - 1U] == '\n');
        json record = {.text = line,
            .text_bytes = (uint32_t)size - 1U,
            .nodes = nodes,
            .nodes_max = NODES_MAX};
        TEST_CHECK(json_parse(&record));
        self.record = &record;
        record_play(&self);
        records += 1;
    }
    (void)printf("%u patterns, %u that the engine does not know, %u runs, %u matches, %u runs with "
                 "lines left behind, %u wrong\n",
        records, self.unknown, self.runs, self.matches, self.left, self.wrong);
    TEST_CHECK(fclose(file) == 0);
    TEST_CHECK(self.matches > 0);
    TEST_CHECK(self.wrong == 0);
    TEST_CHECK(self.unknown == 0);
}

int main(int count, char **arguments) {
    static const test_case cases[] = {
        TEST_CASE(as_in_monaco),
    };
    if (count > 1) file_name = arguments[1];
    return test_run(cases, sizeof(cases) / sizeof(cases[0]));
}

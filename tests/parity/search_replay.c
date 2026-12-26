// The searches of the tests of Monaco. An app goes around the text as these functions do.
#include "base/result.h"
#include "base/tree_nodes.h"
#include "base/units.h"
#include "features/find.h"
#include "json.h"
#include "parity/replay.h"
#include "rules/pattern.h"
#include "rules/pattern_match.h"
#include "rules/pattern_parse.h"
#include "rules/workshop.h"
#include "test.h"
#include "text/blocks.h"
#include "text/document.h"
#include "text/positions.h"
#include "text/reader.h"
#include "text/search.h"

#include <stdbool.h>
#include <stddef.h>
#include <stdint.h>
#include <string.h>

typedef struct query {
    bk_reader reader;
    bk_search_options options;
    const bk_pattern *regex; // NULL if the pattern is the text itself.
    bk_pattern_room *room;
} query;

// A search of either kind.
typedef struct query_search {
    bk_search literal;
    bk_finder find;
    bk_word_ends ends;
    bool is_regex;
} query_search;

static void query_open(const query *self, query_search *search) {
    const bk_search_options *options = &self->options;
    search->is_regex = self->regex != NULL;
    if (!search->is_regex) {
        TEST_CHECK(bk_search_open(&self->reader, options, &search->literal) == BK_OK);
        return;
    }
    // Without an end the pattern sees the line from its start, or the whole text if it has lines.
    uint32_t start = options->start.at;
    if (!options->is_start_apart && (self->regex->flags & BK_PATTERN_LINE_BY_LINE) != 0) start = 0;
    search->ends = bk_word_ends_of(options->separators, options->separators_bytes);
    const bk_finder_options asked = {.pattern = self->regex,
        .room = self->room,
        .ends = options->separators == NULL ? NULL : &search->ends,
        .text_start = {start},
        .start = options->start,
        .text_end = options->end};
    bk_finder_open(&search->find, &self->reader, &asked);
}

static bk_search_state query_step(query_search *search, bk_match *match) {
    return search->is_regex ? bk_finder_next(&search->find, 64, match)
                            : bk_search_next(&search->literal, 64, match);
}

// The first or the last match of a range.
static bool query_run(query *self, uint32_t start, uint32_t end, bool is_last, bk_match *match) {
    self->options.start = (bk_byte){start};
    self->options.end = (bk_byte){end};
    static query_search search;
    query_open(self, &search);
    bool is_found = false;
    bk_match next;
    for (bk_search_state state = query_step(&search, &next); state != BK_SEARCH_END;
        state = query_step(&search, &next)) {
        if (state == BK_SEARCH_MORE) continue;
        is_found = true;
        *match = next;
        if (!is_last) break;
    }
    return is_found;
}

// Up to the end, and then around from the start.
static bool query_next(query *self, const bk_tree_sums *from, bk_match *match) {
    const uint32_t end = bk_reader_end(&self->reader).of[BK_SUM_BYTES];
    if (query_run(self, from->of[BK_SUM_BYTES], end, false, match)) return true;
    return query_run(self, 0, end, false, match);
}

// The last one of each line, going up. A pattern with lines looks at all the text at once.
static bool query_previous(query *self, const bk_tree_sums *from, bk_match *match) {
    self->options.is_start_apart = true;
    self->options.is_end_apart = true;
    const uint32_t end = bk_reader_end(&self->reader).of[BK_SUM_BYTES];
    const bool has_lines = self->regex != NULL ? (self->regex->flags & BK_PATTERN_LINE_BY_LINE) == 0
                                               : memchr(self->options.pattern, '\n',
                                                     self->options.pattern_bytes) != NULL;
    if (has_lines) {
        if (query_run(self, 0, from->of[BK_SUM_BYTES], true, match)) return true;
        return query_run(self, 0, end, true, match);
    }
    const uint32_t count = bk_line_count(&self->reader);
    uint32_t line = from->of[BK_SUM_BREAKS];
    uint32_t to = from->of[BK_SUM_BYTES];
    for (uint32_t looked = 0; looked <= count; looked += 1) {
        const bk_tree_sums start = bk_line_start(&self->reader, (bk_line){line});
        if (query_run(self, start.of[BK_SUM_BYTES], to, true, match)) return true;
        line = line == 0 ? count - 1U : line - 1U;
        to = bk_line_end(&self->reader, (bk_line){line}).of[BK_SUM_BYTES];
    }
    return false;
}

static void match_check(
    replay *self, const bk_reader *reader, const bk_match *match, uint32_t expected) {
    replay_range range = {0};
    const bool is_expected = replay_range_read(self, expected, &range);
    replay_check(self, is_expected == (match != NULL), "whether there is one");
    if (!is_expected || match == NULL) return;
    const bk_tree_sums start = bk_reader_place(reader, match->start);
    const bk_tree_sums end = bk_reader_place(reader, match->end);
    const bk_position first = bk_position_of(reader, &start, BK_ENCODING_UTF16);
    const bk_position last = bk_position_of(reader, &end, BK_ENCODING_UTF16);
    replay_check(self, first.line.at + 1 == range.start_line, "the line of the match");
    replay_check(self, first.column + 1 == range.start_column, "the column of the match");
    replay_check(self, last.line.at + 1 == range.end_line, "the last line of the match");
    replay_check(self, last.column + 1 == range.end_column, "the last column of the match");
}

static void find_all(replay *self, query *asked) {
    const replay_text *text = replay_target(self);
    replay_range range = {0};
    TEST_CHECK(replay_range_read(self, replay_value(self, 6), &range));
    const bk_places places = replay_places(text, &range);
    const int64_t count_max = replay_number(self, 7);
    const uint32_t expected = replay_value(self, 8);
    asked->options.is_start_apart = true;
    asked->options.is_end_apart = true;
    asked->options.start = (bk_byte){places.start.of[BK_SUM_BYTES]};
    asked->options.end = (bk_byte){places.end.of[BK_SUM_BYTES]};
    static query_search search;
    query_open(asked, &search);
    uint32_t count = 0;
    bk_match match;
    for (bk_search_state state = query_step(&search, &match); state != BK_SEARCH_END;
        state = query_step(&search, &match)) {
        if (state == BK_SEARCH_MORE) continue;
        if (count == count_max) break;
        if (count < self->test.nodes[expected].count) {
            match_check(self, &asked->reader, &match, json_item(&self->test, expected, count));
        }
        count += 1;
    }
    replay_check(self, count == self->test.nodes[expected].count, "how many there are");
}

// Whether a pattern may have line breaks, which is what the finder decides when it compiles it.
static void multiline_check(replay *self) {
    static char source[REPLAY_TEXT_BYTES_MAX];
    const uint32_t source_bytes = replay_string(self, replay_value(self, 1), source);
    const bool is_multiline = replay_flag(self, 2);
    workshop *shop = workshop_open();
    bk_pattern pattern;
    const bk_pattern_error error = bk_find_compile(
        &shop->shop, (const uint8_t *)source, source_bytes, false, &pattern);
    if (source_bytes == 0) {
        replay_check(self, error == BK_PATTERN_WRONG && !is_multiline, "nothing to look for");
        return;
    }
    replay_check(self, error == BK_PATTERN_GOOD, "it is a pattern");
    if (error != BK_PATTERN_GOOD) return;
    const bool has_lines = (pattern.flags & BK_PATTERN_LINES) != 0;
    replay_check(self, has_lines == is_multiline, "whether it may have line breaks");
}

bool replay_search(replay *self, const char *name) {
    static char pattern[REPLAY_TEXT_BYTES_MAX];
    static char separators[REPLAY_TEXT_BYTES_MAX];
    if (strcmp(name, "multiline") == 0) {
        multiline_check(self);
        return true;
    }
    const uint32_t pattern_bytes = replay_string(self, replay_value(self, 2), pattern);
    const uint32_t words = replay_value(self, 5);
    const bool has_words = self->test.nodes[words].kind != JSON_NULL;
    const uint32_t separators_bytes = has_words ? replay_string(self, words, separators) : 0;
    query asked = {.reader = bk_document_reader(replay_target(self)->document),
        .options = {.pattern = (const uint8_t *)pattern,
            .pattern_bytes = pattern_bytes,
            .ignores_case = !replay_flag(self, 4),
            .separators = has_words ? (const uint8_t *)separators : NULL,
            .separators_bytes = separators_bytes}};
    bk_pattern pattern_made;
    if (replay_flag(self, 3)) {
        workshop *shop = workshop_open();
        const bk_pattern_error error = bk_find_compile(&shop->shop, asked.options.pattern,
            pattern_bytes, asked.options.ignores_case, &pattern_made);
        if (error != BK_PATTERN_GOOD) {
            // Monaco finds nothing with what is not a pattern.
            const uint32_t answer = replay_value(self, strcmp(name, "find_all") == 0 ? 8 : 7);
            const json_node *node = &self->test.nodes[answer];
            replay_check(self, node->kind == JSON_NULL || node->count == 0, "a wrong pattern");
            return true;
        }
        asked.regex = &pattern_made;
        asked.room = &shop->room;
    }
    if (strcmp(name, "find_all") == 0) {
        find_all(self, &asked);
        return true;
    }
    const uint32_t position = replay_value(self, 6);
    int64_t line = 0;
    int64_t column = 0;
    TEST_CHECK(json_integer(&self->test, json_item(&self->test, position, 0), &line));
    TEST_CHECK(json_integer(&self->test, json_item(&self->test, position, 1), &column));
    const bk_tree_sums from = replay_place(replay_target(self), line, column);
    const bool is_next = strcmp(name, "find_next") == 0;
    TEST_CHECK(is_next || strcmp(name, "find_previous") == 0);
    bk_match match;
    const bool is_found = is_next ? query_next(&asked, &from, &match)
                                  : query_previous(&asked, &from, &match);
    match_check(self, &asked.reader, is_found ? &match : NULL, replay_value(self, 7));
    return true;
}

// The searches of the tests of Monaco. An app goes around the text as these functions do.
#include "base/result.h"
#include "base/tree_nodes.h"
#include "base/units.h"
#include "json.h"
#include "parity/replay.h"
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
    ed_reader reader;
    ed_search_options options;
} query;

// The first or the last match of a range.
static bool query_run(query *self, uint32_t start, uint32_t end, bool is_last, ed_match *match) {
    self->options.start = (ed_byte){start};
    self->options.end = (ed_byte){end};
    ed_search search;
    TEST_CHECK(ed_search_open(&self->reader, &self->options, &search) == ED_OK);
    bool is_found = false;
    ed_match next;
    for (ed_search_state state = ed_search_next(&search, 64, &next); state != ED_SEARCH_END;
        state = ed_search_next(&search, 64, &next)) {
        if (state == ED_SEARCH_MORE) continue;
        is_found = true;
        *match = next;
        if (!is_last) break;
    }
    return is_found;
}

// Up to the end, and then around from the start.
static bool query_next(query *self, const ed_tree_sums *from, ed_match *match) {
    const uint32_t end = ed_reader_end(&self->reader).of[ED_SUM_BYTES];
    if (query_run(self, from->of[ED_SUM_BYTES], end, false, match)) return true;
    return query_run(self, 0, end, false, match);
}

// The last one of each line, going up. A pattern with lines looks at all the text at once.
static bool query_previous(query *self, const ed_tree_sums *from, ed_match *match) {
    self->options.is_apart = true;
    const uint32_t end = ed_reader_end(&self->reader).of[ED_SUM_BYTES];
    if (memchr(self->options.pattern, '\n', self->options.pattern_bytes) != NULL) {
        if (query_run(self, 0, from->of[ED_SUM_BYTES], true, match)) return true;
        return query_run(self, 0, end, true, match);
    }
    const uint32_t count = ed_line_count(&self->reader);
    uint32_t line = from->of[ED_SUM_BREAKS];
    uint32_t to = from->of[ED_SUM_BYTES];
    for (uint32_t looked = 0; looked <= count; looked += 1) {
        const ed_tree_sums start = ed_line_start(&self->reader, (ed_line){line});
        if (query_run(self, start.of[ED_SUM_BYTES], to, true, match)) return true;
        line = line == 0 ? count - 1U : line - 1U;
        to = ed_line_end(&self->reader, (ed_line){line}).of[ED_SUM_BYTES];
    }
    return false;
}

static void match_check(
    replay *self, const ed_reader *reader, const ed_match *match, uint32_t expected) {
    replay_range range = {0};
    const bool is_expected = replay_range_read(self, expected, &range);
    replay_check(self, is_expected == (match != NULL), "whether there is one");
    if (!is_expected || match == NULL) return;
    const ed_tree_sums start = ed_reader_place(reader, match->start);
    const ed_tree_sums end = ed_reader_place(reader, match->end);
    const ed_position first = ed_position_of(reader, &start, ED_ENCODING_UTF16);
    const ed_position last = ed_position_of(reader, &end, ED_ENCODING_UTF16);
    replay_check(self, first.line.at + 1 == range.start_line, "the line of the match");
    replay_check(self, first.column + 1 == range.start_column, "the column of the match");
    replay_check(self, last.line.at + 1 == range.end_line, "the last line of the match");
    replay_check(self, last.column + 1 == range.end_column, "the last column of the match");
}

static void find_all(replay *self, query *asked) {
    const replay_text *text = replay_target(self);
    replay_range range = {0};
    TEST_CHECK(replay_range_read(self, replay_value(self, 6), &range));
    const ed_places places = replay_places(text, &range);
    const int64_t count_max = replay_number(self, 7);
    const uint32_t expected = replay_value(self, 8);
    asked->options.is_apart = true;
    asked->options.start = (ed_byte){places.start.of[ED_SUM_BYTES]};
    asked->options.end = (ed_byte){places.end.of[ED_SUM_BYTES]};
    ed_search search;
    TEST_CHECK(ed_search_open(&asked->reader, &asked->options, &search) == ED_OK);
    uint32_t count = 0;
    ed_match match;
    for (ed_search_state state = ed_search_next(&search, 64, &match); state != ED_SEARCH_END;
        state = ed_search_next(&search, 64, &match)) {
        if (state == ED_SEARCH_MORE) continue;
        if (count == count_max) break;
        if (count < self->test.nodes[expected].count) {
            match_check(self, &asked->reader, &match, json_item(&self->test, expected, count));
        }
        count += 1;
    }
    replay_check(self, count == self->test.nodes[expected].count, "how many there are");
}

// Letters that could be written in another way. All the others are the same in both cases.
static bool has_cases(const char *text, uint32_t size) {
    for (uint32_t at = 0; at < size; at += 1) {
        const uint8_t byte = (uint8_t)text[at];
        if (byte >= 0x80 || (byte >= 'a' && byte <= 'z') || (byte >= 'A' && byte <= 'Z')) {
            return true;
        }
    }
    return false;
}

bool replay_search(replay *self, const char *name) {
    static char pattern[REPLAY_TEXT_BYTES_MAX];
    static char separators[REPLAY_TEXT_BYTES_MAX];
    if (replay_flag(self, 3)) return false; // A regular expression: phase 5a.
    const uint32_t pattern_bytes = replay_string(self, replay_value(self, 2), pattern);
    if (!replay_flag(self, 4) && has_cases(pattern, pattern_bytes)) return false;
    const uint32_t words = replay_value(self, 5);
    const bool has_words = self->test.nodes[words].kind != JSON_NULL;
    const uint32_t separators_bytes = has_words ? replay_string(self, words, separators) : 0;
    query asked = {.reader = ed_document_reader(replay_target(self)->document),
        .options = {.pattern = (const uint8_t *)pattern,
            .pattern_bytes = pattern_bytes,
            .separators = has_words ? (const uint8_t *)separators : NULL,
            .separators_bytes = separators_bytes}};
    if (strcmp(name, "find_all") == 0) {
        find_all(self, &asked);
        return true;
    }
    const uint32_t position = replay_value(self, 6);
    int64_t line = 0;
    int64_t column = 0;
    TEST_CHECK(json_integer(&self->test, json_item(&self->test, position, 0), &line));
    TEST_CHECK(json_integer(&self->test, json_item(&self->test, position, 1), &column));
    const ed_tree_sums from = replay_place(replay_target(self), line, column);
    const bool is_next = strcmp(name, "find_next") == 0;
    TEST_CHECK(is_next || strcmp(name, "find_previous") == 0);
    ed_match match;
    const bool is_found = is_next ? query_next(&asked, &from, &match)
                                  : query_previous(&asked, &from, &match);
    match_check(self, &asked.reader, is_found ? &match : NULL, replay_value(self, 7));
    return true;
}

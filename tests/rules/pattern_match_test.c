#include "rules/pattern_match.h"

#include "json.h"
#include "rules/pattern.h"
#include "rules/pattern_build.h"
#include "rules/pattern_parse.h"
#include "rules/pieces.h"
#include "rules/workshop.h"
#include "test.h"

#include <stdbool.h>
#include <stddef.h>
#include <stdint.h>
#include <stdio.h>
#include <string.h>

#define LINE_BYTES_MAX 65536U
#define NODES_MAX 8192U
#define TEXT_BYTES_MAX 4096U
#define STEPS 10000000U

static char line[LINE_BYTES_MAX];
static json_node nodes[NODES_MAX];

static bk_match_result match_try(const bk_pattern *pattern, bk_pattern_room *room, const char *text,
    uint32_t size, uint32_t *places) {
    const bk_pattern_text where = {.text = (const uint8_t *)text, .size_bytes = size};
    room->steps_left = STEPS;
    return bk_pattern_match(pattern, room, &where, places);
}

// The same in pieces, and in parts of a few steps.
static bk_match_result match_in_parts(const bk_pattern *pattern, bk_pattern_room *room,
    const bk_pattern_text *text, uint32_t steps, uint32_t *places) {
    bk_pattern_run run;
    bk_pattern_run_open(&run, pattern, room, text, places);
    bk_match_result result = BK_MATCH_MORE;
    for (uint32_t part = 0; part < STEPS && result == BK_MATCH_MORE; part += 1) {
        result = bk_pattern_run_go(&run, steps);
    }
    TEST_CHECK(result != BK_MATCH_MORE);
    return result;
}

static bk_match_result match_turn(const bk_pattern *pattern, workshop *self, const char *text,
    uint32_t size, uint32_t turn, uint32_t *places) {
    if (turn == 0) return match_try(pattern, &self->room, text, size, places);
    if (turn == 1) return match_try(pattern, &self->room_small, text, size, places);
    bk_pattern_text put = {.text = (const uint8_t *)text, .size_bytes = size};
    if (turn > 2) (void)pieces_put((const uint8_t *)text, size, turn == 3 ? 1 : 5, &put);
    return match_in_parts(pattern, &self->room, &put, turn == 4 ? 1000 : turn - 1U, places);
}

// The same answer as V8, and the same without marks, in pieces, and with stops in the middle.
static void answer_check(
    const json *record, uint32_t answer, const bk_pattern *pattern, workshop *self) {
    static char text[TEXT_BYTES_MAX];
    const uint32_t size = json_text(record, json_item(record, answer, 0), text, sizeof(text));
    TEST_CHECK(size <= sizeof(text));
    const uint32_t expected = json_item(record, answer, 1);
    const bool is_expected = record->nodes[expected].kind == JSON_ARRAY;
    for (uint32_t turn = 0; turn < 5; turn += 1) {
        uint32_t places[2U * BK_PATTERN_GROUPS_MAX];
        const bk_match_result result = match_turn(pattern, self, text, size, turn, places);
        TEST_CHECK(result != BK_MATCH_GAVE_UP || turn == 1);
        if (result == BK_MATCH_GAVE_UP) continue;
        if ((result == BK_MATCH_FOUND) != is_expected) {
            (void)fprintf(stderr, "%.*s\n", (int32_t)record->text_bytes, record->text);
        }
        TEST_CHECK((result == BK_MATCH_FOUND) == is_expected);
        for (uint32_t index = 0; is_expected && index < 2U * pattern->groups; index += 1) {
            int64_t place = 0;
            TEST_CHECK(json_integer(record, json_item(record, expected, index), &place));
            TEST_CHECK(places[index] == (place < 0 ? BK_PLACE_NONE : (uint32_t)place));
        }
    }
}

static uint32_t flags_read(const json *record) {
    const json_node *node = &record->nodes[json_member(record, 0, "flags")];
    uint32_t flags = 0;
    for (uint32_t at = node->start; at < node->end; at += 1) {
        const char flag = record->text[at];
        TEST_CHECK(flag == 'i' || flag == 'u' || flag == 'm' || flag == 's');
        if (flag == 'i') flags |= BK_PATTERN_IGNORES_CASE;
        if (flag == 'u') flags |= BK_PATTERN_UNICODE;
        if (flag == 'm') flags |= BK_PATTERN_LINES;
        if (flag == 's') flags |= BK_PATTERN_DOT_ALL;
    }
    return flags;
}

static void every_pattern_of_monaco_answers_as_in_v8(void) {
    workshop *self = workshop_open();
    FILE *file = fopen(TEST_PARITY_FOLDER "/recorded/patterns.jsonl", "r");
    TEST_CHECK(file != NULL);
    uint32_t patterns = 0;
    while (fgets(line, sizeof(line), file) != NULL) {
        json record = {.text = line,
            .text_bytes = (uint32_t)strlen(line),
            .nodes = nodes,
            .nodes_max = NODES_MAX};
        TEST_CHECK(json_parse(&record));
        static char source[LINE_BYTES_MAX];
        const uint32_t size = json_text(
            &record, json_member(&record, 0, "source"), source, sizeof(source));
        bk_pattern pattern;
        const bk_pattern_error error = bk_pattern_compile(
            &self->shop, (const uint8_t *)source, size, flags_read(&record), &pattern);
        TEST_CHECK(error == BK_PATTERN_GOOD);
        int64_t groups = 0;
        TEST_CHECK(json_integer(&record, json_member(&record, 0, "groups"), &groups));
        TEST_CHECK(groups == pattern.groups);
        const uint32_t answers = json_member(&record, 0, "answers");
        uint32_t answer = answers + 1U;
        for (uint32_t index = 0; index < record.nodes[answers].count; index += 1) {
            answer_check(&record, answer, &pattern, self);
            answer = record.nodes[answer].next;
        }
        patterns += 1;
    }
    TEST_CHECK(fclose(file) == 0);
    TEST_CHECK(patterns > 2000);
}

// Each one takes longer than the age of the universe to who only goes back.
static void hostile_patterns_end(void) {
    static const char *const patterns[] = {
        "(?:a|a)*b", "(?:a*)*b", "(a+)+b", "(?:a|aa)+$", "(?:.*a){20}b", "(a|b|ab)*c", "(x+x+)+y"};
    workshop *self = workshop_open();
    char text[2001];
    (void)memset(text, 'a', sizeof(text) - 1U);
    text[sizeof(text) - 1U] = '\0';
    for (uint32_t index = 0; index < sizeof(patterns) / sizeof(patterns[0]); index += 1) {
        const bk_pattern pattern = workshop_compile(self, patterns[index], 0);
        uint32_t places[2U * BK_PATTERN_GROUPS_MAX];
        for (uint32_t steps = 1; steps <= 1000000; steps *= 1000) {
            const bk_pattern_text where = {
                .text = (const uint8_t *)text, .size_bytes = sizeof(text) - 1U};
            self->room.steps_left = steps;
            const bk_match_result result = bk_pattern_match(&pattern, &self->room, &where, places);
            // If not for the steps, it gave up because there was no room for more ways.
            TEST_CHECK(result != BK_MATCH_GAVE_UP || steps > 1 || self->room.steps_left == 0);
            TEST_CHECK(self->room.steps_left <= steps);
        }
    }
}

// With less room, the marks are only for the first letters after a start.
static void marks_for_a_part_of_a_text(void) {
    workshop *self = workshop_open();
    const bk_pattern pattern = workshop_compile(self, "a*a*a*b", 0);
    char text[262];
    (void)memset(text, 'a', sizeof(text));
    text[60] = 'c';
    text[261] = 'b';
    bk_pattern_room room = self->room;
    room.marks_words = 8;
    room.steps_left = 1000000;
    uint32_t places[2U * BK_PATTERN_GROUPS_MAX];
    const bk_pattern_text where = {.text = (const uint8_t *)text, .size_bytes = sizeof(text)};
    TEST_CHECK(bk_pattern_match(&pattern, &room, &where, places) == BK_MATCH_FOUND);
    TEST_CHECK(places[0] == 61);
    TEST_CHECK(places[1] == 262);
}

static void it_starts_where_it_is_told(void) {
    workshop *self = workshop_open();
    const bk_pattern pattern = workshop_compile(self, "\\bb(?<=ab|\\Bb|^b|.b)", 0);
    uint32_t places[2U * BK_PATTERN_GROUPS_MAX];
    bk_pattern_text where = {.text = (const uint8_t *)"a b b", .size_bytes = 5, .from = 1};
    self->room.steps_left = STEPS;
    TEST_CHECK(bk_pattern_match(&pattern, &self->room, &where, places) == BK_MATCH_FOUND);
    TEST_CHECK(places[0] == 2);
    where.is_anchored = true;
    TEST_CHECK(bk_pattern_match(&pattern, &self->room, &where, places) == BK_MATCH_NONE);
    where.from = 4;
    TEST_CHECK(bk_pattern_match(&pattern, &self->room, &where, places) == BK_MATCH_FOUND);
    TEST_CHECK(places[1] == 5);
}

// What JavaScript answers for each one, where it was not the same (#39).
static void as_in_javascript(void) {
    static const struct {
        const char *source;
        const char *text;
        uint32_t flags;
        bool is_found;
    } cases[] = {
        {"^(\xC3\xA9)\\1$", "\xC3\xA9\xC3\x89", BK_PATTERN_IGNORES_CASE, true},
        {"^(\xC3\xA9)\\1$", "\xC3\xA9\xC3\x89", 0, false},
        // The Kelvin sign and `k`, and then `ß` and its capital, are the same only with `u`.
        {"^(k)\\1$", "k\xE2\x84\xAA", BK_PATTERN_IGNORES_CASE, false},
        {"^(k)\\1$", "k\xE2\x84\xAA", BK_PATTERN_IGNORES_CASE | BK_PATTERN_UNICODE, true},
        {"^(\xC3\x9F)\\1$", "\xC3\x9F\xE1\xBA\x9E", BK_PATTERN_IGNORES_CASE, false},
        {"\\W", "s", BK_PATTERN_IGNORES_CASE | BK_PATTERN_UNICODE, false},
        {"\\W", "K", BK_PATTERN_IGNORES_CASE | BK_PATTERN_UNICODE, false},
        {"a\\b", "a\xC5\xBF", BK_PATTERN_IGNORES_CASE | BK_PATTERN_UNICODE, false},
        {"a\\b", "a\xC5\xBF", BK_PATTERN_IGNORES_CASE, true},
        {"a\\B", "a\xE2\x84\xAA", BK_PATTERN_IGNORES_CASE | BK_PATTERN_UNICODE, true},
        {"^[\\c1]$", "\x11", 0, true},
        {"[\\c1]", "\\c1", 0, false},
        {"^[\\c_]$", "\x1F", 0, true},
        {"^[\\c!]$", "c", 0, true},
        {"^\\c1$", "\\c1", 0, true},
    };
    workshop *self = workshop_open();
    for (uint32_t index = 0; index < sizeof(cases) / sizeof(cases[0]); index += 1) {
        const bk_pattern pattern = workshop_compile(self, cases[index].source, cases[index].flags);
        uint32_t places[2U * BK_PATTERN_GROUPS_MAX];
        const char *text = cases[index].text;
        const bk_match_result result = match_try(
            &pattern, &self->room, text, (uint32_t)strlen(text), places);
        if ((result == BK_MATCH_FOUND) != cases[index].is_found) (void)printf("case %u\n", index);
        TEST_CHECK((result == BK_MATCH_FOUND) == cases[index].is_found);
    }
}

static void start_after_the_end(void) {
    workshop *self = workshop_open();
    const bk_pattern pattern = workshop_compile(self, "a", 0);
    uint32_t places[2U * BK_PATTERN_GROUPS_MAX];
    const bk_pattern_text where = {.text = (const uint8_t *)"a", .size_bytes = 1, .from = 2};
    (void)bk_pattern_match(&pattern, &self->room, &where, places);
}

static void misuse_stops_the_program(void) {
    TEST_CHECK_ASSERTS(start_after_the_end, "text->from <= text->size_bytes");
}

int main(void) {
    static const test_case cases[] = {
        TEST_CASE(every_pattern_of_monaco_answers_as_in_v8),
        TEST_CASE(hostile_patterns_end),
        TEST_CASE(marks_for_a_part_of_a_text),
        TEST_CASE(it_starts_where_it_is_told),
        TEST_CASE(as_in_javascript),
        TEST_CASE(misuse_stops_the_program),
    };
    return test_run(cases, sizeof(cases) / sizeof(cases[0]));
}

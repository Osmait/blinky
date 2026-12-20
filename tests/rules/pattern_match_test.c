#include "rules/pattern_match.h"

#include "json.h"
#include "rules/pattern.h"
#include "rules/pattern_build.h"
#include "rules/pattern_parse.h"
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

// The same answer as V8, and the same without marks.
static void answer_check(
    const json *record, uint32_t answer, const bk_pattern *pattern, workshop *self) {
    static char text[TEXT_BYTES_MAX];
    const uint32_t size = json_text(record, json_item(record, answer, 0), text, sizeof(text));
    TEST_CHECK(size <= sizeof(text));
    const uint32_t expected = json_item(record, answer, 1);
    const bool is_expected = record->nodes[expected].kind == JSON_ARRAY;
    for (uint32_t turn = 0; turn < 2; turn += 1) {
        uint32_t places[2U * BK_PATTERN_GROUPS_MAX];
        bk_pattern_room *room = turn == 0 ? &self->room : &self->room_small;
        const bk_match_result result = match_try(pattern, room, text, size, places);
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
        TEST_CASE(it_starts_where_it_is_told),
        TEST_CASE(misuse_stops_the_program),
    };
    return test_run(cases, sizeof(cases) / sizeof(cases[0]));
}

#include "view/decorations.h"

#include "base/arena.h"
#include "base/result.h"
#include "json.h"
#include "test.h"
#include "text/app.h"
#include "text/document.h"
#include "text/marks.h"

#include <stdalign.h>
#include <stdbool.h>
#include <stdint.h>
#include <stdio.h>
#include <string.h>

#define RECORD_BYTES_MAX 16384U
#define NODES_MAX 8192U
#define ADDED_MAX 64U

static alignas(BK_ARENA_ALIGNMENT_BYTES_MAX) uint8_t memory_of_decorations[16384];
static char record_text[RECORD_BYTES_MAX];
static json_node nodes[NODES_MAX];
static app_memory memory;
static bk_document *document;
static bk_decorations decorations;
static bk_mark added[ADDED_MAX];
static uint32_t added_marks[ADDED_MAX]; // How each one sticks.
static uint32_t added_count;

static void decorations_open(const char *text, uint32_t count_max) {
    memory = (app_memory){.allocations = 0};
    document = app_document(&memory, text, 65536);
    bk_arena arena = bk_arena_open(memory_of_decorations, sizeof(memory_of_decorations));
    decorations = bk_decorations_create(&arena, count_max);
    TEST_CHECK(bk_decorations_attach(&decorations, document) == BK_OK);
    added_count = 0;
}

static void decorations_close(void) {
    bk_decorations_detach(&decorations, document);
    TEST_CHECK(bk_document_destroy(document) == BK_OK);
}

static uint32_t number(const json *record, uint32_t list, uint32_t index) {
    int64_t value = 0;
    TEST_CHECK(json_integer(record, json_item(record, list, index), &value));
    TEST_CHECK(value >= 0);
    return (uint32_t)value;
}

// The kinds of `oracle/decorations.mjs`. The look is which one it is.
static bk_decoration decoration_of(uint32_t which, uint32_t kind, uint32_t owner) {
    uint32_t paint = BK_PAINT_TEXT;
    if ((kind & 1U) != 0) paint |= BK_PAINT_BACK;
    if ((kind & 2U) != 0) paint |= BK_PAINT_GLYPH;
    if ((kind & 4U) != 0) paint |= BK_PAINT_RULER;
    uint32_t flags = 0;
    if ((kind & 8U) != 0) flags |= BK_DECORATION_IS_PROBLEM;
    if ((kind & 16U) != 0) flags |= BK_DECORATION_IS_FONT;
    return (bk_decoration){.look = which, .owner = owner, .paint = paint, .flags = flags};
}

static uint32_t marks_of(uint32_t kind, uint32_t stickiness) {
    static const uint32_t sticks[] = {
        BK_MARK_END_AFTER, BK_MARK_START_AFTER, 0, BK_MARK_START_AFTER | BK_MARK_END_AFTER};
    TEST_CHECK(stickiness < 4);
    return sticks[stickiness] | ((kind & 32U) != 0 ? BK_MARK_COLLAPSES : 0U);
}

static void step_do(const json *record, uint32_t step) {
    char does[16] = {0};
    TEST_CHECK(json_text(record, json_item(record, step, 0), does, sizeof(does)) < sizeof(does));
    const uint32_t first = number(record, step, 1);
    if (strcmp(does, "add") == 0) {
        TEST_CHECK(added_count < ADDED_MAX);
        const uint32_t kind = number(record, step, 4);
        added_marks[added_count] = number(record, step, 5);
        const bk_decoration_options options = {
            .range = {.start = first, .end = number(record, step, 2)},
            .marks = marks_of(kind, added_marks[added_count]),
            .decoration = decoration_of(added_count, kind, number(record, step, 3))};
        TEST_CHECK(bk_decorations_add(&decorations, &options, &added[added_count]) == BK_OK);
        added_count += 1;
    } else if (strcmp(does, "edit") == 0) {
        char text[16] = {0};
        const uint32_t end = number(record, step, 2);
        TEST_CHECK(
            json_text(record, json_item(record, step, 3), text, sizeof(text)) < sizeof(text));
        app_edit(document, first, end, text);
    } else if (strcmp(does, "owner") == 0) {
        bk_decorations_clear(&decorations, first);
    } else if (strcmp(does, "remove") == 0) {
        bk_decorations_remove(&decorations, added[first]);
    } else {
        TEST_CHECK(first < added_count);
        const bk_mark mark = added[first];
        bk_decoration_options options = {.range = bk_marks_range(&decorations.marks, mark),
            .marks = decorations.marks.nodes[mark.index].flags,
            .decoration = bk_decorations_get(&decorations, mark)};
        if (strcmp(does, "change") == 0) {
            options.range.start = number(record, step, 2);
            options.range.end = number(record, step, 3);
        } else {
            TEST_CHECK(strcmp(does, "kind") == 0);
            const uint32_t kind = number(record, step, 2);
            options.marks = marks_of(kind, added_marks[first]);
            options.decoration = decoration_of(first, kind, options.decoration.owner);
        }
        bk_decorations_change(&decorations, mark, &options);
    }
}

static void answer_check(const json *record, uint32_t question, uint32_t answer) {
    const uint32_t without = number(record, question, 3);
    uint32_t paint = BK_PAINT_ALL;
    if ((without & 4U) != 0) paint = BK_PAINT_GLYPH;
    if ((without & 8U) != 0) paint = BK_PAINT_RULER;
    const uint32_t problems = (without & 1U) != 0 ? BK_DECORATION_IS_PROBLEM : 0U;
    const uint32_t fonts = (without & 2U) != 0 ? BK_DECORATION_IS_FONT : 0U;
    const bk_decorations_filter filter = {
        .owner = number(record, question, 2), .paint = paint, .without = problems | fonts};
    const bk_mark_range range = {
        .start = number(record, question, 0), .end = number(record, question, 1)};
    bk_mark_range found_all[ADDED_MAX] = {{.start = 0}};
    bool is_found[ADDED_MAX] = {false};
    uint32_t count = 0;
    uint32_t start = 0;
    bk_decoration_found found;
    bk_decorations_walk walk = bk_decorations_search(&decorations, range, &filter);
    while (bk_decorations_next(&decorations, &walk, &found)) {
        const uint32_t which = found.decoration.look;
        TEST_CHECK(which < ADDED_MAX);
        TEST_CHECK(!is_found[which]);
        TEST_CHECK(found.range.start >= start);
        start = found.range.start;
        is_found[which] = true;
        found_all[which] = found.range;
        count += 1;
    }
    uint32_t expected = 0;
    for (; json_item(record, answer, expected) != JSON_NONE; expected += 1) {
        const uint32_t item = json_item(record, answer, expected);
        const uint32_t which = number(record, item, 0);
        TEST_CHECK(which < ADDED_MAX);
        TEST_CHECK(is_found[which]);
        TEST_CHECK(found_all[which].start == number(record, item, 1));
        TEST_CHECK(found_all[which].end == number(record, item, 2));
    }
    TEST_CHECK(count == expected);
}

static void the_decorations_of_monaco(void) {
    FILE *file = fopen(TEST_PARITY_FOLDER "/recorded/decorations.jsonl", "r");
    TEST_CHECK(file != NULL);
    uint32_t count = 0;
    while (fgets(record_text, sizeof(record_text), file) != NULL) {
        json record = {.text = record_text,
            .text_bytes = (uint32_t)strlen(record_text),
            .nodes = nodes,
            .nodes_max = NODES_MAX};
        TEST_CHECK(json_parse(&record));
        char text[256] = {0};
        const uint32_t start = json_member(&record, 0, "text");
        TEST_CHECK(json_text(&record, start, text, sizeof(text)) < sizeof(text));
        decorations_open(text, ADDED_MAX);
        const uint32_t steps = json_member(&record, 0, "steps");
        for (uint32_t index = 0; json_item(&record, steps, index) != JSON_NONE; index += 1) {
            const uint32_t step = json_item(&record, steps, index);
            step_do(&record, json_item(&record, step, 0));
            answer_check(&record, json_item(&record, step, 1), json_item(&record, step, 2));
        }
        decorations_close();
        count += 1;
    }
    TEST_CHECK(fclose(file) == 0);
    TEST_CHECK(count == 150);
}

static void there_is_room_for_so_many(void) {
    decorations_open("one two", 2);
    const bk_decoration_options options = {.range = {.start = 0, .end = 3},
        .decoration = {.look = 7, .owner = 1, .order = -3, .paint = BK_PAINT_BACK, .lane = 2}};
    TEST_CHECK(bk_decorations_add(&decorations, &options, &added[0]) == BK_OK);
    TEST_CHECK(bk_decorations_add(&decorations, &options, &added[1]) == BK_OK);
    uint64_t version = decorations.version;
    TEST_CHECK(bk_decorations_add(&decorations, &options, &added[2]) == BK_LIMIT_REACHED);
    TEST_CHECK(decorations.version == version);
    const bk_decoration kept = bk_decorations_get(&decorations, added[1]);
    TEST_CHECK(kept.look == 7);
    TEST_CHECK(kept.order == -3);
    TEST_CHECK(kept.lane == 2);
    bk_decorations_remove(&decorations, added[0]);
    TEST_CHECK(decorations.version > version);
    version = decorations.version;
    TEST_CHECK(bk_decorations_add(&decorations, &options, &added[2]) == BK_OK);
    TEST_CHECK(decorations.version > version);
    version = decorations.version;
    bk_decorations_change(&decorations, added[2], &options);
    TEST_CHECK(decorations.version > version);
    version = decorations.version;
    bk_decorations_clear(&decorations, 1);
    TEST_CHECK(decorations.version > version);
    TEST_CHECK(decorations.marks.count == 0);
    // Another time, nothing of before is there.
    TEST_CHECK(bk_decorations_add(&decorations, &options, &added[0]) == BK_OK);
    bk_decorations_detach(&decorations, document);
    TEST_CHECK(bk_decorations_attach(&decorations, document) == BK_OK);
    TEST_CHECK(decorations.marks.count == 0);
    decorations_close();
}

static int32_t direction_at(uint32_t start, uint32_t end, uint32_t owner, uint32_t without) {
    const bk_decorations_filter filter = {.owner = owner, .without = without};
    return bk_decorations_direction(
        &decorations, (bk_mark_range){.start = start, .end = end}, &filter);
}

// `one`, `two` and `six`, with a line for each one.
static void the_direction_of_a_line(void) {
    decorations_open("one\ntwo\nsix", 4);
    TEST_CHECK(direction_at(0, 3, 0, 0) == 0);
    // It paints nothing, and touches the first two lines.
    bk_decoration_options options = {.range = {.start = 1, .end = 4},
        .decoration = {.owner = 1, .flags = BK_DECORATION_FROM_RIGHT}};
    TEST_CHECK(bk_decorations_add(&decorations, &options, &added[0]) == BK_OK);
    TEST_CHECK(decorations.directed_count == 1);
    TEST_CHECK(direction_at(0, 3, 0, 0) == 1);
    TEST_CHECK(direction_at(4, 7, 0, 0) == 1);
    TEST_CHECK(direction_at(8, 11, 0, 0) == 0);
    TEST_CHECK(direction_at(0, 3, 1, 0) == 1);
    TEST_CHECK(direction_at(0, 3, 2, 0) == 0);
    options.decoration.flags = BK_DECORATION_FROM_LEFT | BK_DECORATION_IS_PROBLEM;
    TEST_CHECK(bk_decorations_add(&decorations, &options, &added[1]) == BK_OK);
    TEST_CHECK(direction_at(0, 3, 0, 0) == 0);
    TEST_CHECK(direction_at(0, 3, 0, BK_DECORATION_IS_PROBLEM) == 1);
    TEST_CHECK(bk_decorations_add(&decorations, &options, &added[2]) == BK_OK);
    TEST_CHECK(direction_at(0, 3, 0, 0) == -1);
    TEST_CHECK(decorations.directed_count == 3);
    const bk_decoration kept = bk_decorations_get(&decorations, added[2]);
    TEST_CHECK(kept.flags == options.decoration.flags);
    TEST_CHECK(kept.paint == 0 && kept.lane == 0);
    options.decoration.flags = BK_DECORATION_WHOLE_LINE;
    bk_decorations_change(&decorations, added[1], &options);
    TEST_CHECK(decorations.directed_count == 2);
    TEST_CHECK(direction_at(0, 3, 0, 0) == 0);
    bk_decorations_remove(&decorations, added[2]);
    TEST_CHECK(decorations.directed_count == 1);
    bk_decorations_clear(&decorations, 1);
    TEST_CHECK(decorations.directed_count == 0);
    decorations_close();
}

// Everything that one may say comes back.
static void all_the_bits_are_kept(void) {
    decorations_open("one two", 2);
    const bk_decoration_options options = {
        .decoration = {.paint = BK_PAINT_ALL, .flags = BK_DECORATION_FLAGS, .lane = UINT8_MAX}};
    TEST_CHECK(bk_decorations_add(&decorations, &options, &added[0]) == BK_OK);
    const bk_decoration kept = bk_decorations_get(&decorations, added[0]);
    TEST_CHECK(kept.paint == BK_PAINT_ALL);
    TEST_CHECK(kept.flags == BK_DECORATION_FLAGS);
    TEST_CHECK(kept.lane == UINT8_MAX);
    decorations_close();
}

static void one_that_was_removed(void) {
    decorations_open("one two", 2);
    const bk_decoration_options options = {.decoration = {.paint = BK_PAINT_BACK}};
    TEST_CHECK(bk_decorations_add(&decorations, &options, &added[0]) == BK_OK);
    bk_decorations_remove(&decorations, added[0]);
    bk_decorations_change(&decorations, added[0], &options);
}

static void misuse_stops_the_program(void) {
    TEST_CHECK_ASSERTS(one_that_was_removed, "bk_marks_is_used(&decorations->marks, decoration)");
}

int main(void) {
    static const test_case cases[] = {
        TEST_CASE(the_decorations_of_monaco),
        TEST_CASE(there_is_room_for_so_many),
        TEST_CASE(the_direction_of_a_line),
        TEST_CASE(all_the_bits_are_kept),
        TEST_CASE(misuse_stops_the_program),
    };
    return test_run(cases, sizeof(cases) / sizeof(cases[0]));
}

#include "text/marks.h"

#include "blinky.h"

#include "base/arena.h"
#include "base/result.h"
#include "json.h"
#include "test.h"
#include "text/app.h"
#include "text/document.h"
#include "text/edit.h"
#include "text/marks_model.h"
#include "text/room.h"

#include <stdalign.h>
#include <stdbool.h>
#include <stdint.h>
#include <stdio.h>
#include <string.h>

#define MARKS 120U
#define LETTERS 4U
#define RECORD_BYTES_MAX 4096U
#define NODES_MAX 1024U
#define ACTIONS 6000U
#define MANY 20000U
#define DEPTH_MAX 60U

static alignas(
    BK_ARENA_ALIGNMENT_BYTES_MAX) uint8_t memory_of_marks[(MANY + 2U) * sizeof(bk_mark_node)];
static char record_text[RECORD_BYTES_MAX];
static json_node nodes[NODES_MAX];
static uint8_t actions[ACTIONS];

static bk_marks marks_open(uint32_t count_max) {
    bk_arena arena = bk_arena_open(memory_of_marks, sizeof(memory_of_marks));
    return bk_marks_create(&arena, count_max);
}

static bk_mark mark_add(bk_marks *marks, uint32_t start, uint32_t end, uint32_t flags) {
    const bk_mark_options options = {
        .range = {.start = start, .end = end}, .flags = flags, .value = start};
    bk_mark added;
    TEST_CHECK(bk_marks_add(marks, &options, &added) == BK_OK);
    return added;
}

static uint32_t record_number(const json *record, uint32_t node) {
    int64_t value = 0;
    TEST_CHECK(json_integer(record, node, &value));
    TEST_CHECK(value >= 0 && value < 1000);
    return (uint32_t)value;
}

// Every range of the letters, with each way to stick, in the order of `oracle/marks.mjs`.
static void marks_add_all(bk_marks *marks, bk_mark *added) {
    // Always grows, never, only at its start, only at its end.
    static const uint32_t stickiness[] = {
        BK_MARK_END_AFTER, BK_MARK_START_AFTER, 0, BK_MARK_START_AFTER | BK_MARK_END_AFTER};
    uint32_t count = 0;
    for (uint32_t start = 0; start <= LETTERS; start += 1) {
        for (uint32_t end = start; end <= LETTERS; end += 1) {
            for (uint32_t kind = 0; kind < 8; kind += 1) {
                const uint32_t collapses = kind % 2U == 1U ? BK_MARK_COLLAPSES : 0U;
                added[count] = mark_add(marks, start, end, stickiness[kind / 2U] | collapses);
                count += 1;
            }
        }
    }
    TEST_CHECK(count == MARKS);
}

static void record_check(const json *record) {
    app_memory memory = {.allocations = 0};
    bk_document *document = app_document(&memory, "abcd", 4096);
    bk_marks marks = marks_open(MARKS);
    TEST_CHECK(bk_marks_attach(&marks, document) == BK_OK);
    bk_mark added[MARKS];
    marks_add_all(&marks, added);

    const uint32_t moves = json_member(record, 0, "moves");
    const blk_edit edit = {.start = record_number(record, json_member(record, 0, "start")),
        .end = record_number(record, json_member(record, 0, "end")),
        .text = (const uint8_t *)"xxxxxx",
        .text_bytes = record_number(record, json_member(record, 0, "letters")),
        .flags = record->nodes[moves].kind == JSON_TRUE ? BLK_EDIT_MOVES_ANCHORS : 0U};
    const bk_edit_batch batch = {.edits = &edit, .count = 1, .forgets = true};
    bk_answer answer;
    TEST_CHECK(bk_document_edit(document, &batch, &answer) == BK_OK);

    const uint32_t after = json_member(record, 0, "after");
    for (uint32_t index = 0; index < MARKS; index += 1) {
        const uint32_t expected = json_item(record, after, index);
        TEST_CHECK(expected != JSON_NONE);
        const bk_mark_range range = bk_marks_range(&marks, added[index]);
        TEST_CHECK(range.start == record_number(record, json_item(record, expected, 0)));
        TEST_CHECK(range.end == record_number(record, json_item(record, expected, 1)));
    }
    bk_marks_detach(&marks, document);
    TEST_CHECK(bk_document_destroy(document) == BK_OK);
}

static void every_mark_moves_as_in_monaco(void) {
    FILE *file = fopen(TEST_PARITY_FOLDER "/recorded/marks.jsonl", "r");
    TEST_CHECK(file != NULL);
    uint32_t count = 0;
    while (fgets(record_text, sizeof(record_text), file) != NULL) {
        json record = {.text = record_text,
            .text_bytes = (uint32_t)strlen(record_text),
            .nodes = nodes,
            .nodes_max = NODES_MAX};
        TEST_CHECK(json_parse(&record));
        record_check(&record);
        count += 1;
    }
    TEST_CHECK(fclose(file) == 0);
    TEST_CHECK(count == 150);
}

static void random_steps_are_as_in_the_list(void) {
    for (uint32_t seed = 0; seed < 20; seed += 1) {
        test_random random = {.state = seed};
        for (uint32_t at = 0; at < ACTIONS; at += 1) {
            actions[at] = (uint8_t)(test_random_next(&random) >> 8U);
        }
        marks_model_run(actions, ACTIONS);
    }
}

static uint32_t depth_of(const bk_marks *marks) {
    uint32_t depth_max = 0;
    for (uint32_t index = 0; index < marks->count_top; index += 1) {
        if (marks->nodes[index].age % 2U == 0) continue;
        uint32_t depth = 1;
        uint32_t parent = marks->nodes[index].parent;
        while (parent != UINT32_MAX) {
            depth += 1;
            parent = marks->nodes[parent].parent;
        }
        if (depth > depth_max) depth_max = depth;
    }
    return depth_max;
}

// The best tree of so many has 15 levels, and one that nobody cares for would have 20,000.
static void the_tree_is_short_in_any_order(void) {
    static bk_mark added[MANY];
    for (uint32_t order = 0; order < 3; order += 1) {
        bk_marks marks = marks_open(MANY);
        for (uint32_t at = 0; at < MANY; at += 1) {
            uint32_t start = at;
            if (order == 1) start = MANY - at;
            if (order == 2) start = 7;
            added[at] = mark_add(&marks, start, start + 1U, 0);
        }
        TEST_CHECK(depth_of(&marks) < DEPTH_MAX);
        // From the one above, so that each one makes others rise.
        for (uint32_t count = 0; count < MANY / 2U; count += 1) {
            const uint32_t root = marks.root;
            bk_marks_remove(&marks, (bk_mark){.index = root, .age = marks.nodes[root].age});
        }
        TEST_CHECK(marks.count == MANY / 2U);
        TEST_CHECK(depth_of(&marks) < DEPTH_MAX);
        for (uint32_t at = 0; at < MANY; at += 1) {
            if (bk_marks_is_used(&marks, added[at])) bk_marks_remove(&marks, added[at]);
        }
        TEST_CHECK(marks.root == UINT32_MAX);
    }
}

static void there_is_a_limit_and_old_numbers_are_known(void) {
    bk_marks marks = marks_open(3);
    const bk_mark first = mark_add(&marks, 1, 2, 0);
    (void)mark_add(&marks, 1, 2, 0);
    (void)mark_add(&marks, 0, 9, 0);
    const bk_mark_options options = {.range = {.start = 4, .end = 5}};
    bk_mark added;
    TEST_CHECK(bk_marks_add(&marks, &options, &added) == BK_LIMIT_REACHED);
    bk_marks_remove(&marks, first);
    TEST_CHECK(!bk_marks_is_used(&marks, first));
    TEST_CHECK(bk_marks_add(&marks, &options, &added) == BK_OK);
    TEST_CHECK(added.index == first.index);
    TEST_CHECK(added.age != first.age);
    bk_marks_clear(&marks);
    TEST_CHECK(marks.count == 0);
    TEST_CHECK(!bk_marks_is_used(&marks, added));
    const bk_mark again = mark_add(&marks, 0, 0, 0);
    TEST_CHECK(bk_marks_is_used(&marks, again));
    TEST_CHECK(!bk_marks_is_used(&marks, (bk_mark){.index = 3, .age = 1}));
}

static void use_one_that_was_removed(void) {
    bk_marks marks = marks_open(3);
    const bk_mark mark = mark_add(&marks, 1, 2, 0);
    bk_marks_remove(&marks, mark);
    (void)mark_add(&marks, 1, 2, 0);
    (void)bk_marks_range(&marks, mark);
}

static void remove_one_twice(void) {
    bk_marks marks = marks_open(3);
    const bk_mark mark = mark_add(&marks, 1, 2, 0);
    (void)mark_add(&marks, 1, 2, 0);
    bk_marks_remove(&marks, mark);
    bk_marks_remove(&marks, mark);
}

static void use_one_out_of_range(void) {
    bk_marks marks = marks_open(3);
    (void)mark_add(&marks, 1, 2, 0);
    (void)bk_marks_range(&marks, (bk_mark){.index = 1, .age = 1});
}

static void add_one_backwards(void) {
    bk_marks marks = marks_open(3);
    (void)mark_add(&marks, 2, 1, 0);
}

static void misuse_stops_the_program(void) {
    TEST_CHECK_ASSERTS(use_one_that_was_removed, "marks->nodes[mark.index].age == mark.age");
    TEST_CHECK_ASSERTS(remove_one_twice, "marks->nodes[mark.index].age == mark.age");
    TEST_CHECK_ASSERTS(use_one_out_of_range, "mark.index < marks->count_top");
    TEST_CHECK_ASSERTS(add_one_backwards, "options->range.start <= options->range.end");
}

int main(void) {
    static const test_case cases[] = {
        TEST_CASE(every_mark_moves_as_in_monaco),
        TEST_CASE(random_steps_are_as_in_the_list),
        TEST_CASE(the_tree_is_short_in_any_order),
        TEST_CASE(there_is_a_limit_and_old_numbers_are_known),
        TEST_CASE(misuse_stops_the_program),
    };
    return test_run(cases, sizeof(cases) / sizeof(cases[0]));
}

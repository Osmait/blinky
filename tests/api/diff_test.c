// The difference of two texts, with only `blinky.h`.
#define BLK_UNSTABLE
#include "blinky.h"

#include "test.h"
#include "text/app.h"

#include <stddef.h>
#include <stdint.h>
#include <string.h>

typedef struct two_texts {
    app_memory memory;
    blk_document *original;
    blk_document *modified;
    blk_diff *diff;
} two_texts;

static blk_document *document_open(two_texts *self, const char *text) {
    const blk_document_options options = {.size = sizeof(options),
        .allocator = app_allocator(&self->memory),
        .text = (const uint8_t *)text,
        .text_bytes = strlen(text),
        .text_bytes_max = 4096};
    blk_document *document = NULL;
    TEST_CHECK(blk_document_create(&options, &document) == BLK_OK);
    return document;
}

static blk_diff_options options_of(two_texts *self) {
    return (blk_diff_options){.size = sizeof(blk_diff_options),
        .lines_max = 100,
        .text_bytes_max = 4096,
        .allocator = app_allocator(&self->memory)};
}

static void two_open(two_texts *self, const char *original, const char *modified) {
    *self = (two_texts){.memory = {.allocations = 0}};
    self->original = document_open(self, original);
    self->modified = document_open(self, modified);
    const blk_diff_options options = options_of(self);
    TEST_CHECK(blk_diff_create(&options, &self->diff) == BLK_OK);
}

static void two_close(two_texts *self) {
    blk_diff_destroy(self->diff);
    TEST_CHECK(blk_document_destroy(self->original) == BLK_OK);
    TEST_CHECK(blk_document_destroy(self->modified) == BLK_OK);
    TEST_CHECK(self->memory.alive == 0);
}

static blk_diff_question question_of(const two_texts *self, uint32_t flags) {
    return (blk_diff_question){.size = sizeof(blk_diff_question),
        .flags = flags,
        .original = blk_document_text(self->original),
        .modified = blk_document_text(self->modified)};
}

static blk_diff_info two_run(two_texts *self, uint32_t flags, uint32_t work) {
    const blk_diff_question question = question_of(self, flags);
    TEST_CHECK(blk_diff_open(self->diff, &question) == BLK_OK);
    blk_diff_info info = {.size = sizeof(info)};
    TEST_CHECK(blk_diff_info_get(self->diff, &info) == BLK_BUSY);
    uint32_t calls = 0;
    while (blk_diff_run(self->diff, work) == 0) {
        calls += 1;
        TEST_CHECK(calls < 100000U);
    }
    TEST_CHECK(blk_diff_run(self->diff, work) == 1);
    TEST_CHECK(blk_diff_info_get(self->diff, &info) == BLK_OK);
    return info;
}

static void range_check(const blk_range *range, uint64_t start, uint64_t end) {
    TEST_CHECK(range->start == start);
    TEST_CHECK(range->end == end);
}

static void lines_check(const blk_line_range *range, uint32_t start, uint32_t end) {
    TEST_CHECK(range->start == start);
    TEST_CHECK(range->end == end);
}

static void what_changed(void) {
    two_texts self;
    two_open(&self, "a\nb\nc\nd", "a\nx\nc\nd\ne");
    for (uint32_t work = 0; work < 1000U; work = work * 10U + 1U) {
        const blk_diff_info info = two_run(&self, 0, work);
        TEST_CHECK(info.changes_count == 2 && info.moves_count == 0);
        TEST_CHECK(info.is_late == 0 && info.is_coarse == 0 && info.lacks_moves == 0);
        blk_diff_change changes[3];
        TEST_CHECK(blk_diff_changes(self.diff, 0, changes, 3) == 2);
        lines_check(&changes[0].lines.original, 1, 2);
        lines_check(&changes[0].lines.modified, 1, 2);
        lines_check(&changes[1].lines.original, 4, 4);
        lines_check(&changes[1].lines.modified, 4, 5);
        blk_diff_part part;
        TEST_CHECK(changes[0].parts_count == 1);
        TEST_CHECK(blk_diff_parts(self.diff, changes[0].parts_first, &part, 1) == 1);
        range_check(&part.original, 2, 3);
        range_check(&part.modified, 2, 3);
        // One at a time, and none after the last one.
        TEST_CHECK(blk_diff_changes(self.diff, 1, changes, 1) == 1);
        lines_check(&changes[0].lines.original, 4, 4);
        TEST_CHECK(blk_diff_changes(self.diff, 2, changes, 1) == 0);
        TEST_CHECK(blk_diff_changes(self.diff, 0, NULL, 0) == 0);
    }
    two_close(&self);
}

static void blanks_count_if_nobody_says_otherwise(void) {
    two_texts self;
    two_open(&self, "a\nb\nc", "a\n  b\nc");
    TEST_CHECK(two_run(&self, 0, 100).changes_count == 1);
    TEST_CHECK(two_run(&self, BLK_DIFF_IGNORES_BLANKS, 100).changes_count == 0);
    two_close(&self);
}

static void lines_that_went_to_another_place(void) {
    static const char part[] = "static void first_function(void) {\n    do_something_long();\n"
                               "    return_what_it_was_asked_for();\n}\n";
    static const char rest[] = "int one;\nint two;\nint three;\nint four;\nint five;\n";
    char original[512] = "";
    char modified[512] = "";
    test_text_add(original, sizeof(original), part);
    test_text_add(original, sizeof(original), rest);
    test_text_add(modified, sizeof(modified), rest);
    test_text_add(modified, sizeof(modified), part);
    two_texts self;
    two_open(&self, original, modified);
    TEST_CHECK(two_run(&self, 0, 100).moves_count == 0);
    const blk_diff_info info = two_run(&self, BLK_DIFF_MOVES, 100);
    TEST_CHECK(info.moves_count == 1);
    blk_diff_move move;
    TEST_CHECK(blk_diff_moves(self.diff, 0, &move, 1) == 1);
    const uint32_t lines = move.lines.original.end - move.lines.original.start;
    TEST_CHECK(lines >= 3);
    TEST_CHECK(move.lines.modified.end - move.lines.modified.start == lines);
    TEST_CHECK(move.changes_count == 0); // It is the same text.
    TEST_CHECK(blk_diff_moves(self.diff, 1, &move, 1) == 0);
    two_close(&self);
}

static void a_text_with_too_many_lines(void) {
    two_texts self;
    char many[256] = "";
    for (uint32_t line = 0; line < 100; line += 1) test_text_add(many, sizeof(many), "\n");
    two_open(&self, "a", many);
    const blk_diff_question question = question_of(&self, 0);
    TEST_CHECK(blk_diff_open(self.diff, &question) == BLK_LIMIT_REACHED);
    TEST_CHECK(blk_diff_run(self.diff, 1) == 1); // Nobody waits for ever.
    blk_diff_info info = {.size = sizeof(info)};
    TEST_CHECK(blk_diff_info_get(self.diff, &info) == BLK_INVALID);
    blk_diff_part part;
    TEST_CHECK(blk_diff_parts(self.diff, 0, &part, 1) == 0);
    two_close(&self);
}

static void what_makes_no_sense(void) {
    two_texts self;
    two_open(&self, "a", "b");
    blk_diff_question question = question_of(&self, 8);
    TEST_CHECK(blk_diff_open(self.diff, &question) == BLK_UNSUPPORTED);
    question = question_of(&self, 0);
    question.modified = NULL;
    TEST_CHECK(blk_diff_open(self.diff, &question) == BLK_INVALID);
    blk_diff *other = NULL;
    blk_diff_options options = options_of(&self);
    options.lines_max = 0;
    TEST_CHECK(blk_diff_create(&options, &other) == BLK_INVALID);
    options.lines_max = UINT32_MAX;
    TEST_CHECK(blk_diff_create(&options, &other) == BLK_INVALID);
    options = options_of(&self);
    options.text_bytes_max = UINT64_MAX;
    TEST_CHECK(blk_diff_create(&options, &other) == BLK_INVALID);
    options = options_of(&self);
    self.memory.fails_at = self.memory.allocations + 1U;
    TEST_CHECK(blk_diff_create(&options, &other) == BLK_OUT_OF_MEMORY);
    TEST_CHECK(other == NULL);
    blk_diff_info info = {.size = 1};
    TEST_CHECK(blk_diff_info_get(self.diff, &info) == BLK_INVALID);
    two_close(&self);
}

int main(void) {
    static const test_case cases[] = {
        TEST_CASE(what_changed),
        TEST_CASE(blanks_count_if_nobody_says_otherwise),
        TEST_CASE(lines_that_went_to_another_place),
        TEST_CASE(a_text_with_too_many_lines),
        TEST_CASE(what_makes_no_sense),
    };
    return test_run(cases, sizeof(cases) / sizeof(cases[0]));
}

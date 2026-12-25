// The way of showing an edit. `looks_replay` compares it with Monaco, and here is each rule of the
// table of `docs/budgets/next-edit.md`.
#include "features/edit_look.h"

#include "base/arena.h"
#include "base/result.h"
#include "features/edit_lines.h"
#include "features/edit_piece.h"
#include "test.h"
#include "text/app.h"
#include "text/document.h"
#include "text/reader.h"

#include <stdalign.h>
#include <stdbool.h>
#include <stdint.h>
#include <string.h>

#define MEMORY_BYTES 8192U

static alignas(BK_ARENA_ALIGNMENT_BYTES_MAX) uint8_t memory[MEMORY_BYTES];

typedef struct look_case {
    const char *text;
    uint32_t start;
    uint32_t end;
    const char *with;
    uint32_t cursor;
    bk_edit_shift shift;
    bool goes_beside;
    bool is_rename;
    bk_edit_look look;
} look_case;

static void look_check(const look_case *self) {
    app_memory app = {.allocations = 0};
    bk_document *document = app_document(&app, self->text, 4096);
    const bk_reader reader = bk_document_reader(document);
    bk_arena arena = bk_arena_open(memory, sizeof(memory));
    const bk_edit_lines_limits limits = {.pieces = 1, .lines = 16, .text_bytes = 1024};
    bk_edit_lines lines = bk_edit_lines_create(&arena, &limits);
    const bk_edit_piece piece = {
        .edit = {.start = {self->start},
            .end = {self->end},
            .text = {(const uint8_t *)self->with, (uint32_t)strlen(self->with)}}};
    TEST_CHECK(bk_edit_lines_set(&lines, &reader, &piece, 1));
    const bk_edit_look_question question = {.reader = &reader,
        .pieces = &piece,
        .lines = &lines,
        .count = 1,
        .cursor = {self->cursor},
        .shift = self->shift,
        .goes_beside = self->goes_beside,
        .is_rename = self->is_rename};
    TEST_CHECK(bk_edit_look_of(&question) == self->look);
    TEST_CHECK(bk_document_destroy(document) == BK_OK);
}

static void each_rule(void) {
    static const look_case cases[] = {
        {"let a = b;\n", 9, 9, "cd", 0, .look = BK_EDIT_LOOK_INSERTION},
        {"let a = b;\n", 9, 9, "cd", 10, .look = BK_EDIT_LOOK_LINES},
        {"let a = b;\n", 9, 9, "cd", 11, .look = BK_EDIT_LOOK_INSERTION},
        {"let a = b;\n", 9, 9, "cd", 0, BK_EDIT_SHIFT_NEVER, .look = BK_EDIT_LOOK_WORDS},
        {"let a = b;\n", 9, 9, "cd", 0, .is_rename = true, .look = BK_EDIT_LOOK_WORDS},
        {"let a = b;\n", 4, 6, "", 0, .look = BK_EDIT_LOOK_DELETION},
        {"a\nb\n", 1, 1, "\nc\nd", 0, .look = BK_EDIT_LOOK_ROWS},
        {"a\nb\n", 1, 1, "\nc", 0, BK_EDIT_SHIFT_ASIDE, .look = BK_EDIT_LOOK_BESIDE},
        {"let a = b;\n", 4, 5, "total", 0, .look = BK_EDIT_LOOK_WORDS},
        {"let a = b;\n", 4, 5, "\ttotal", 0, .look = BK_EDIT_LOOK_LINES},
        {"a\nb\n", 0, 3, "c\nd", 0, .goes_beside = true, .look = BK_EDIT_LOOK_BESIDE},
        {"a\nb\n", 0, 3, "c\nd", 0, .look = BK_EDIT_LOOK_LINES},
    };
    for (uint32_t index = 0; index < sizeof(cases) / sizeof(cases[0]); index += 1) {
        look_check(&cases[index]);
    }
}

static void what_is_covered(void) {
    const bk_edit_lines lines = {.first = 4, .old_count = 1, .new_count = 2};
    const bk_edit_span words = bk_edit_look_covers(BK_EDIT_LOOK_WORDS, &lines);
    TEST_CHECK(words.start == 5 && words.end == 6);
    const bk_edit_span under = bk_edit_look_covers(BK_EDIT_LOOK_LINES, &lines);
    TEST_CHECK(under.start == 5 && under.end == 8);
    const bk_edit_span beside = bk_edit_look_covers(BK_EDIT_LOOK_BESIDE, &lines);
    TEST_CHECK(beside.start == beside.end);
}

static void word_is(const char *text, const bk_edit_piece *piece, uint32_t start, uint32_t end) {
    app_memory app = {.allocations = 0};
    bk_document *document = app_document(&app, text, 4096);
    const bk_reader reader = bk_document_reader(document);
    bk_arena arena = bk_arena_open(memory, sizeof(memory));
    const bk_edit_lines_limits limits = {.pieces = 1, .lines = 16, .text_bytes = 1024};
    bk_edit_lines lines = bk_edit_lines_create(&arena, &limits);
    TEST_CHECK(bk_edit_lines_set(&lines, &reader, piece, 1));
    const bk_edit_look_question question = {
        .reader = &reader, .pieces = piece, .lines = &lines, .count = 1};
    bk_edit_word word = {.start = {0}};
    TEST_CHECK(bk_edit_look_words(&question, &word) == 1);
    TEST_CHECK(word.start.at == start && word.end.at == end);
    TEST_CHECK(bk_document_destroy(document) == BK_OK);
}

static void whole_words(void) {
    const bk_edit_piece inside = {
        .edit = {.start = {5}, .end = {6}, .text = {(const uint8_t *)"X", 1}}};
    word_is("let total = 1", &inside, 4, 9);
    // It would only go in, so it takes all up to the blanks.
    const bk_edit_piece after = {
        .edit = {.start = {4}, .end = {4}, .text = {(const uint8_t *)"X", 1}}};
    word_is("let (a) = 1", &after, 4, 7);
    // It ends in the next line, before the column where it starts.
    const bk_edit_piece lines = {
        .edit = {.start = {1}, .end = {4}, .text = {(const uint8_t *)"(\n", 2}}};
    word_is(" ..\nabc", &lines, 1, 7);
}

int main(void) {
    static const test_case cases[] = {
        TEST_CASE(each_rule),
        TEST_CASE(what_is_covered),
        TEST_CASE(whole_words),
    };
    return test_run(cases, sizeof(cases) / sizeof(cases[0]));
}

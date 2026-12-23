// The brackets of rows, against what they are in a text that says it: `frame_model.c` compares them
// with the text in random sessions, and here there are more in a row than the ones of a question.
#include "view/bracket_looks.h"

#include "base/arena.h"
#include "base/result.h"
#include "blinky.h"
#include "blinky_grammars.h"
#include "edit/tokens.h"
#include "language/bracket_pairs.h"
#include "rules/grammar.h"
#include "test.h"
#include "text/app.h"
#include "text/document.h"
#include "view/line_walk.h"
#include "view/projection.h"
#include "view/row_pieces.h"

#include <stdalign.h>
#include <stdbool.h>
#include <stddef.h>
#include <stdint.h>

#define GROUP 8U // Brackets.
#define GROUPS 200U
#define LOOKS 3U
#define LOOK_FIRST 10U

typedef struct looks_world {
    app_memory memory;
    bk_languages *languages;
    bk_document *document;
    bk_tokens tokens;
    bk_bracket_pairs pairs;
    bk_projection projection;
    bk_row_pieces pieces;
    bk_bracket_seen seen;
} looks_world;

static alignas(BK_ARENA_ALIGNMENT_BYTES_MAX) uint8_t memory_of_looks[1U << 20U];

static void looks_open(looks_world *self, const char *text) {
    *self = (looks_world){.tokens = {.source = BK_TOKENS_NONE}};
    const blk_grammar *grammars[] = {blk_grammar_typescript()};
    const blk_allocator allocator = app_allocator(&self->memory);
    TEST_CHECK(bk_languages_create(&allocator, grammars, 1, &self->languages) == BK_OK);
    bk_arena arena = bk_arena_open(memory_of_looks, sizeof(memory_of_looks));
    const bk_projection_limits limits = {
        .spans_max = 64, .zones_max = 4, .tall_max = 2, .hints_max = 4, .hint_text_max = 256};
    self->projection = bk_projection_create(&arena, &limits);
    self->pairs = bk_bracket_pairs_create(&arena, self->languages, 4096);
    const bk_row_pieces_limits pieces = {
        .items_max = 16, .looks_max = GROUP * GROUPS, .marks_max = GROUP * GROUPS};
    self->pieces = bk_row_pieces_create(&arena, &pieces);
    self->seen = bk_bracket_seen_create(&arena);
    bk_arena_seal(&arena);
    self->document = app_document(&self->memory, text, 65536);
    const bk_line_rules rules = {
        .widths = {.narrow = 10, .wide = 20, .control = 10, .tab_size = 4}};
    TEST_CHECK(bk_projection_attach(&self->projection, self->document, &rules) == BK_OK);
    const bk_bracket_text_of of = {
        .document = self->document, .tokens = &self->tokens, .tab_size = 4};
    TEST_CHECK(bk_bracket_pairs_open(&self->pairs, &of) == BK_OK);
    uint32_t lines = UINT32_MAX;
    TEST_CHECK(bk_bracket_pairs_run(&self->pairs, &lines));
    const bk_bracket_looks looks = {.pairs = &self->pairs,
        .look_first = LOOK_FIRST,
        .looks_count = LOOKS,
        .look_unexpected = 99};
    bk_bracket_seen_open(&self->seen, &looks);
}

static void looks_close(looks_world *self) {
    bk_bracket_pairs_close(&self->pairs);
    bk_projection_detach(&self->projection);
    TEST_CHECK(bk_document_destroy(self->document) == BK_OK);
    bk_languages_destroy(self->languages);
}

// The marks of a row, which stay in `pieces`.
static uint32_t row_marks_get(looks_world *self, uint32_t row, uint32_t bytes_max) {
    const bk_view_row view = bk_projection_row(&self->projection, row);
    const bk_bracket_row own = {.projection = &self->projection,
        .row = &view,
        .bytes = view.bytes < bytes_max ? view.bytes : bytes_max};
    bk_row_pieces_clear(&self->pieces);
    const uint64_t number = bk_bracket_seen_mark(&self->seen, &own, &self->pieces);
    TEST_CHECK(number == bk_bracket_seen_number(&self->seen, &own));
    TEST_CHECK(self->pieces.left_out == 0);
    return self->pieces.marks_count;
}

static uint64_t row_number(looks_world *self, uint32_t row) {
    const bk_view_row view = bk_projection_row(&self->projection, row);
    const bk_bracket_row own = {.projection = &self->projection, .row = &view, .bytes = view.bytes};
    return bk_bracket_seen_number(&self->seen, &own);
}

static void more_than_one_question(void) {
    static looks_world self;
    static char text[(GROUP * GROUPS) + 1U];
    static const char group[] = "(([()]))"; // Its levels are 0, 1, 2 and 3.
    for (uint32_t index = 0; index < GROUP * GROUPS; index += 1) {
        text[index] = group[index % GROUP];
    }
    looks_open(&self, text);
    TEST_CHECK(row_marks_get(&self, 0, UINT32_MAX) == GROUP * GROUPS);
    for (uint32_t index = 0; index < GROUP * GROUPS; index += 1) {
        const bk_row_mark *mark = &self.pieces.marks[index];
        const uint32_t at = index % GROUP;
        const uint32_t level = at < GROUP / 2U ? at : GROUP - 1U - at;
        TEST_CHECK(mark->range.start == index && mark->range.end == index + 1U);
        TEST_CHECK(mark->look == LOOK_FIRST + (level % LOOKS));
    }
    TEST_CHECK(self.seen.asks > 1);
    // Only the letters that are painted.
    TEST_CHECK(row_marks_get(&self, 0, 5) == 5);
    looks_close(&self);
}

static void one_question_for_many_rows(void) {
    static looks_world self;
    looks_open(&self, "(\n(a)\n[\n(a)\n]\n)\n]\n(a)\n(a)");
    const uint64_t one = row_number(&self, 1);
    TEST_CHECK(one != row_number(&self, 3)); // One level more.
    TEST_CHECK(row_marks_get(&self, 6, UINT32_MAX) == 1);
    TEST_CHECK(self.pieces.marks[0].look == 99);
    TEST_CHECK(one != row_number(&self, 7)); // One level less.
    TEST_CHECK(row_number(&self, 7) == row_number(&self, 8));
    const uint32_t asks = self.seen.asks;
    TEST_CHECK(asks <= 2);
    // The rows go down, but a row above is asked for again.
    TEST_CHECK(row_number(&self, 1) == one);
    TEST_CHECK(self.seen.asks <= asks + 1U);
    looks_close(&self);
}

#define SCREEN_ROWS 60U

// How many questions a frame of the first rows makes.
static uint32_t screen_asks(looks_world *self) {
    const bk_bracket_looks looks = self->seen.looks;
    bk_bracket_seen_open(&self->seen, &looks);
    for (uint32_t row = 0; row < SCREEN_ROWS; row += 1) (void)row_number(self, row);
    return self->seen.asks;
}

static void few_questions_after_a_change(void) {
    static looks_world self;
    static char text[(SCREEN_ROWS * 40U) + 1U];
    static const char line[] = "    value = one(two[3], four + five);  \n";
    for (uint32_t index = 0; index < SCREEN_ROWS * 40U; index += 1) text[index] = line[index % 40U];
    looks_open(&self, text);
    bk_bracket_seen_forget(&self.seen);
    // Nothing changed: maybe only one row asks, so each question is small.
    TEST_CHECK(screen_asks(&self) > 1);
    const uint64_t version = self.pairs.version;
    const uint64_t last = row_number(&self, SCREEN_ROWS - 1U);
    app_edit(self.document, 0, 0, "(");
    bk_bracket_pairs_ready(&self.pairs);
    TEST_CHECK(self.pairs.version != version);
    bk_bracket_seen_forget(&self.seen);
    TEST_CHECK(screen_asks(&self) == 1);
    TEST_CHECK(row_number(&self, SCREEN_ROWS - 1U) != last);
    // The rows of the same frame are made again.
    TEST_CHECK(screen_asks(&self) == 0);
    TEST_CHECK(row_number(&self, SCREEN_ROWS - 1U) != last);
    looks_close(&self);
}

int main(void) {
    static const test_case cases[] = {
        TEST_CASE(more_than_one_question),
        TEST_CASE(one_question_for_many_rows),
        TEST_CASE(few_questions_after_a_change),
    };
    return test_run(cases, sizeof(cases) / sizeof(cases[0]));
}

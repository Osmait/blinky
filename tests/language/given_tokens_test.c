#include "language/given_tokens.h"

#include "blinky.h"

#include "base/arena.h"
#include "base/result.h"
#include "edit/tokens.h"
#include "language/given_model.h"
#include "test.h"
#include "text/app.h"
#include "text/document.h"
#include "text/edit.h"
#include "text/marks.h"
#include "text/reader.h"
#include "text/room.h"

#include <stdalign.h>
#include <stdbool.h>
#include <stddef.h>
#include <stdint.h>
#include <string.h>

#define TEXT_MAX 4096U
#define GIVEN_MAX 512U
#define ACTIONS_MAX 2000U
#define SEEDS 60U
#define MERGED_MAX 20U

typedef struct world {
    app_memory memory;
    bk_document *document;
    bk_given given;
} world;

static alignas(BK_ARENA_ALIGNMENT_BYTES_MAX) uint8_t memory_of_given[64U * 1024U];

static void world_open(world *self, const char *text, bool keeps_lines) {
    self->memory = (app_memory){.allocations = 0};
    self->document = app_document(&self->memory, text, TEXT_MAX);
    bk_arena arena = bk_arena_open(memory_of_given, sizeof(memory_of_given));
    self->given = bk_given_create(&arena, GIVEN_MAX, keeps_lines);
    TEST_CHECK(bk_given_attach(&self->given, self->document) == BK_OK);
}

static void world_close(world *self) {
    bk_given_detach(&self->given);
    TEST_CHECK(bk_document_destroy(self->document) == BK_OK);
}

static bk_result world_set(
    world *self, bk_mark_range range, const bk_given_token *tokens, uint32_t count) {
    const bk_given_answer answer = {
        .version = self->document->version, .range = range, .tokens = tokens, .count = count};
    uint32_t left_out = 0;
    const bk_result result = bk_given_set(&self->given, &answer, &left_out);
    TEST_CHECK(left_out == 0);
    return result;
}

static uint32_t world_count(const world *self) {
    return self->given.shown.tokens;
}

// The tests of Monaco write tokens as |this|, and || is a bar.
static uint32_t state_read(const char *state, char *text, bk_given_token *tokens) {
    uint32_t bytes = 0;
    uint32_t count = 0;
    bool is_open = false;
    for (const char *at = state; *at != '\0'; at += 1) {
        if (*at != '|') {
            text[bytes] = *at;
            bytes += 1;
        } else if (is_open) {
            tokens[count].end = bytes;
            count += 1;
            is_open = false;
        } else {
            tokens[count] = (bk_given_token){.start = bytes, .value = 5};
            is_open = true;
        }
    }
    text[bytes] = '\0';
    TEST_CHECK(!is_open);
    return count;
}

static void state_check(const world *self, const char *expected) {
    static char text[TEXT_MAX];
    static bk_given_token tokens[64];
    const uint32_t count = state_read(expected, text, tokens);
    const bk_reader reader = bk_document_reader(self->document);
    app_text_check(&reader, text);
    bk_given_walk walk = bk_given_search(
        &self->given, (bk_mark_range){.start = 0, .end = TEXT_MAX});
    bk_given_token found;
    for (uint32_t index = 0; index < count; index += 1) {
        TEST_CHECK(bk_given_next(&self->given, &walk, &found));
        TEST_CHECK(found.start == tokens[index].start);
        TEST_CHECK(found.end == tokens[index].end);
        TEST_CHECK(found.value == 5);
    }
    TEST_CHECK(!bk_given_next(&self->given, &walk, &found));
}

static void state_open(world *self, const char *state) {
    static char text[TEXT_MAX];
    static bk_given_token tokens[64];
    const uint32_t count = state_read(state, text, tokens);
    world_open(self, text, false);
    TEST_CHECK(world_set(self, (bk_mark_range){0, (uint32_t)strlen(text)}, tokens, count) == BK_OK);
    state_check(self, state);
}

typedef struct written_edit {
    uint32_t start;
    uint32_t end;
    const char *text;
} written_edit;

static void state_edit(world *self, const written_edit *edits, uint32_t count) {
    blk_edit made[8];
    TEST_CHECK(count <= 8);
    for (uint32_t index = 0; index < count; index += 1) {
        made[index] = (blk_edit){.start = edits[index].start,
            .end = edits[index].end,
            .text = (const uint8_t *)edits[index].text,
            .text_bytes = strlen(edits[index].text)};
    }
    const bk_edit_batch batch = {.edits = made, .count = count, .forgets = true};
    bk_answer answer;
    TEST_CHECK(bk_document_edit(self->document, &batch, &answer) == BK_OK);
}

// `tokensStore.test.ts` --------------------------------------------------------------------------

static void one_edit_is_as_in_monaco(void) {
    static const struct {
        const char *before;
        written_edit edit;
        const char *after;
    } cases[] = {
        // "issue #86303 - color shifting between different tokens"
        {"import { |URI| } from 'vs/base/common/uri';\nconst foo = |URI|.parse('hey');",
            {50, 51, ""},
            "import { |URI| } from 'vs/base/common/uri';\nconst fo = |URI|.parse('hey');"},
        // "deleting a newline"
        {"import { |URI| } from 'vs/base/common/uri';\nconst foo = |URI|.parse('hey');",
            {41, 42, ""},
            "import { |URI| } from 'vs/base/common/uri';const foo = |URI|.parse('hey');"},
        // "inserting a newline"
        {"import { |URI| } from 'vs/base/common/uri';const foo = |URI|.parse('hey');",
            {41, 41, "\n"},
            "import { |URI| } from 'vs/base/common/uri';\nconst foo = |URI|.parse('hey');"},
        // "deleting a newline 2"
        {"import { \n    |URI| } from 'vs/base/common/uri';const foo = |URI|.parse('hey');",
            {9, 14, ""},
            "import { |URI| } from 'vs/base/common/uri';const foo = |URI|.parse('hey');"},
    };
    for (uint32_t index = 0; index < sizeof(cases) / sizeof(cases[0]); index += 1) {
        world self;
        state_open(&self, cases[index].before);
        state_edit(&self, &cases[index].edit, 1);
        state_check(&self, cases[index].after);
        world_close(&self);
    }
}

// "issue #179268: a complex edit"
static void a_complex_edit(void) {
    world self;
    state_open(&self,
        "|export| |'interior_material_selector.dart'|;\n"
        "|export| |'mileage_selector.dart'|;\n"
        "|export| |'owners_selector.dart'|;\n"
        "|export| |'price_selector.dart'|;\n"
        "|export| |'seat_count_selector.dart'|;\n"
        "|export| |'year_selector.dart'|;\n"
        "|export| |'winter_options_selector.dart'|;|export| |'camera_selector.dart'|;");
    // The start of each line, in bytes.
    enum { SIX = 42 + 32 + 31 + 30 + 35, SEVEN = SIX + 29 };
    static const written_edit edits[] = {
        {8, 8, "camera_selector.dart';\nexport '"},
        {SIX + 8, SEVEN + 8, ""},
        {SEVEN + 38, SEVEN + 38, "\n"},
        {SEVEN + 46, SEVEN + 47, "ye"},
        {SEVEN + 48, SEVEN + 50, ""},
        {SEVEN + 51, SEVEN + 52, ""},
    };
    state_edit(&self, edits, 6);
    state_check(&self, "|export| |'|camera_selector.dart';\n"
                       "export 'interior_material_selector.dart';\n"
                       "|export| |'mileage_selector.dart'|;\n"
                       "|export| |'owners_selector.dart'|;\n"
                       "|export| |'price_selector.dart'|;\n"
                       "|export| |'seat_count_selector.dart'|;\n"
                       "|export| |'||winter_options_selector.dart'|;\n"
                       "|export| |'year_selector.dart'|;");
    world_close(&self);
}

#define PARTIAL_LINE ((size_t)11) // "abcdefghij\n"

static bk_given_token partial_token(uint32_t line, uint32_t value) {
    const uint32_t start = line * (uint32_t)PARTIAL_LINE;
    return (bk_given_token){.start = start + 5U, .end = start + 9U, .value = value};
}

static void partial_open(world *self) {
    static char text[(50U * PARTIAL_LINE) + 1U];
    for (uint32_t line = 0; line < 50; line += 1) {
        memcpy(&text[line * PARTIAL_LINE], "abcdefghij\n", PARTIAL_LINE + 1U);
    }
    world_open(self, text, false);
}

static void partial_set(world *self, uint32_t first, uint32_t last, uint32_t from, uint32_t to) {
    bk_given_token tokens[20];
    uint32_t count = 0;
    for (uint32_t line = from; line <= to; line += 5) {
        tokens[count] = partial_token(line, line);
        count += 1;
    }
    const uint32_t line_bytes = (uint32_t)PARTIAL_LINE;
    const bk_mark_range range = {.start = first * line_bytes, .end = (last * line_bytes) + 1U};
    TEST_CHECK(world_set(self, range, tokens, count) == BK_OK);
}

// The colours of a part of a line, with what was given over them.
typedef struct merged_line {
    bk_token tokens[MERGED_MAX];
    bk_given_values values[MERGED_MAX];
    uint32_t count;
} merged_line;

static merged_line world_merge(
    const world *self, uint32_t start, uint32_t end, const bk_token *tokens, uint32_t count) {
    merged_line made;
    bk_given_merged to = {.tokens = made.tokens, .values = made.values, .max = MERGED_MAX};
    const bk_given_line line = {
        .start = start, .end = end - start, .tokens = tokens, .count = count};
    bk_given_merge(&self->given, &line, 0, &to);
    TEST_CHECK(to.left_out == 0);
    made.count = to.count;
    return made;
}

static const bk_token plain_token = {.start = 0};

static void partial_check(const world *self, uint32_t line, uint32_t value) {
    const uint32_t start = line * (uint32_t)PARTIAL_LINE;
    const merged_line made = world_merge(self, start, start + PARTIAL_LINE - 1U, &plain_token, 1);
    TEST_CHECK(made.values[0].of[0] == BK_GIVEN_NONE);
    if (value == BK_GIVEN_NONE) {
        TEST_CHECK(made.count == 1);
        return;
    }
    TEST_CHECK(made.count == 3);
    TEST_CHECK(made.tokens[1].start == 5);
    TEST_CHECK(made.values[1].of[0] == value);
    TEST_CHECK(made.values[1].of[1] == BK_GIVEN_NONE);
    TEST_CHECK(made.tokens[2].start == 9);
    TEST_CHECK(made.values[2].of[0] == BK_GIVEN_NONE);
}

// "partial tokens 1", "2" and "3", and "bug".
static void parts_of_the_text_take_the_place_of_others(void) {
    world self;
    partial_open(&self);
    partial_set(&self, 0, 30, 5, 30);
    partial_set(&self, 17, 41, 20, 40);
    partial_set(&self, 0, 30, 5, 30);
    partial_check(&self, 10, 10);
    partial_check(&self, 40, 40);
    TEST_CHECK(world_count(&self) == 8);
    partial_set(&self, 6, 35, 10, 30);
    partial_set(&self, 16, 41, 20, 40);
    partial_check(&self, 20, 20);
    partial_set(&self, 10, 15, 15, 15);
    partial_check(&self, 5, 5);
    partial_check(&self, 10, BK_GIVEN_NONE);
    partial_check(&self, 15, 15);
    // "issue #94133: Semantic colors stick around when using (only) range provider"
    partial_set(&self, 0, 49, 1, 0);
    TEST_CHECK(world_count(&self) == 0);
    TEST_CHECK(self.given.shown.count == 0);
    // "BUG: setPartial with split that creates empty first piece with invalid line numbers"
    partial_set(&self, 11, 11, 11, 11);
    partial_set(&self, 1, 5, 1, 0);
    partial_check(&self, 11, 11);
    // "piece with startLineNumber 0 and endLineNumber -1 after encompassing deletion"
    app_edit(self.document, 0, 20U * PARTIAL_LINE, "");
    TEST_CHECK(world_count(&self) == 0);
    world_close(&self);
}

// "issue #95949: Identifiers are colored in bold when targetting keywords"
static void what_is_over_a_token_cuts_it(void) {
    world self;
    world_open(&self, "const hello = 123;", false);
    const bk_given_token token = {.start = 6, .end = 11, .value = 9};
    TEST_CHECK(world_set(&self, (bk_mark_range){6, 11}, &token, 1) == BK_OK);
    static const bk_token tokens[] = {{.start = 0, .type = 1}, {.start = 5, .type = 2},
        {.start = 14, .type = 3}, {.start = 17, .type = 4}};
    const merged_line made = world_merge(&self, 0, 18, tokens, 4);
    TEST_CHECK(made.count == 6);
    static const uint32_t starts[] = {0, 5, 6, 11, 14, 17};
    static const uint32_t types[] = {1, 2, 2, 2, 3, 4};
    for (uint32_t index = 0; index < 6; index += 1) {
        TEST_CHECK(made.tokens[index].start == starts[index]);
        TEST_CHECK(made.tokens[index].type == types[index]);
        TEST_CHECK(made.values[index].of[0] == (index == 2 ? 9 : BK_GIVEN_NONE));
    }
    world_close(&self);
}

// "issue #91936: Semantic token color highlighting fails on line with selected text"
static void a_line_with_many(void) {
    world self;
    world_open(&self, "                    else if ($s = 08) then '\\b'", false);
    static const uint32_t places[] = {
        20, 24, 25, 27, 28, 29, 29, 31, 32, 33, 34, 36, 36, 37, 38, 42, 43, 47};
    bk_given_token tokens[9];
    for (uint32_t index = 0; index < 9; index += 1) {
        tokens[index] = (bk_given_token){.start = places[(size_t)index * 2U],
            .end = places[((size_t)index * 2U) + 1U],
            .value = 100U + index};
    }
    TEST_CHECK(world_set(&self, (bk_mark_range){0, 47}, tokens, 9) == BK_OK);
    const merged_line made = world_merge(&self, 0, 47, &plain_token, 1);
    TEST_CHECK(made.count == 16);
    static const uint32_t ends[] = {20, 24, 25, 27, 28, 29, 31, 32, 33, 34, 36, 37, 38, 42, 43, 47};
    static const uint32_t values[] = {
        0, 100, 0, 101, 0, 102, 103, 0, 104, 0, 105, 106, 0, 107, 0, 108};
    for (uint32_t index = 0; index < 16; index += 1) {
        const uint32_t end = index == 15 ? 47 : made.tokens[index + 1U].start;
        TEST_CHECK(end == ends[index]);
        const uint32_t value = values[index] == 0 ? BK_GIVEN_NONE : values[index];
        TEST_CHECK(made.values[index].of[0] == value);
    }
    world_close(&self);
}

// Ours -------------------------------------------------------------------------------------------

// Monaco leaves the last letter of a token without its colour when one is written before it, and
// two tokens one over another when it is written between them.
static void a_letter_at_an_end_is_of_one_token(void) {
    world self;
    state_open(&self, "a |foo||bar| b");
    state_edit(&self, &(written_edit){2, 2, "x"}, 1);
    state_check(&self, "a |xfoo||bar| b");
    state_edit(&self, &(written_edit){6, 6, "9"}, 1);
    state_check(&self, "a |xfoo9||bar| b");
    state_edit(&self, &(written_edit){10, 10, "Z"}, 1);
    state_check(&self, "a |xfoo9||barZ| b");
    state_edit(&self, &(written_edit){11, 11, "_"}, 1);
    state_check(&self, "a |xfoo9||barZ|_ b");
    state_edit(&self, &(written_edit){7, 7, "yy"}, 1);
    state_check(&self, "a |xfoo9|yy|barZ|_ b");
    world_close(&self);
}

static void a_break_cuts_a_token_unless_it_keeps_lines(void) {
    world self;
    state_open(&self, "a |/* foo */| b");
    state_edit(&self, &(written_edit){5, 5, "x\ny"}, 1);
    state_check(&self, "a |/* |x\nyfoo */ b");
    world_close(&self);
    world_open(&self, "a /* foo */ b", true);
    const bk_given_token token = {.start = 2, .end = 11, .value = 5};
    TEST_CHECK(world_set(&self, (bk_mark_range){2, 11}, &token, 1) == BK_OK);
    app_edit(self.document, 5, 5, "x\ny");
    state_check(&self, "a |/* x\nyfoo */| b");
    // Each line has its part.
    const merged_line made = world_merge(&self, 7, 16, &plain_token, 1);
    TEST_CHECK(made.count == 2);
    TEST_CHECK(made.values[0].of[0] == 5);
    TEST_CHECK(made.tokens[1].start == 7);
    TEST_CHECK(made.values[1].of[0] == BK_GIVEN_NONE);
    world_close(&self);
}

static void a_late_answer_goes_through_what_it_missed(void) {
    world self;
    state_open(&self, "one two three");
    const uint64_t version = self.document->version;
    app_edit(self.document, 0, 0, "zero ");
    app_edit(self.document, 8, 9, "");
    static const bk_given_token tokens[] = {{0, 3, 5}, {4, 7, 5}, {8, 13, 5}};
    bk_given_answer answer = {
        .version = version, .range = {.start = 0, .end = 13}, .tokens = tokens, .count = 3};
    uint32_t left_out = 7;
    TEST_CHECK(bk_given_set(&self.given, &answer, &left_out) == BK_OK);
    TEST_CHECK(left_out == 0);
    state_check(&self, "zero |one||two| |three|");
    // One of a text that has not come yet.
    answer.version = self.document->version + 1U;
    TEST_CHECK(bk_given_set(&self.given, &answer, &left_out) == BK_INVALID);
    // And one that is too old.
    for (uint32_t index = 0; index < BK_GIVEN_CHANGES_MAX; index += 1) {
        app_edit(self.document, 0, 0, " ");
    }
    answer.version = version + 2U;
    TEST_CHECK(bk_given_set(&self.given, &answer, &left_out) == BK_OK);
    app_edit(self.document, 0, 0, " ");
    TEST_CHECK(bk_given_set(&self.given, &answer, &left_out) == BK_INVALID);
    TEST_CHECK(world_count(&self) == 3);
    world_close(&self);
}

// Monaco keeps both of them, and one covers the other when the line is painted.
static void a_token_over_another_is_cut(void) {
    world self;
    world_open(&self, "one two three", false);
    static const bk_given_token tokens[] = {
        {0, 5, 5}, {2, 4, 5}, {4, 9, 5}, {9, 9, 5}, {12, 99, 5}};
    TEST_CHECK(world_set(&self, (bk_mark_range){0, 13}, tokens, 5) == BK_OK);
    state_check(&self, "|one t||wo t|hre|e|");
    world_close(&self);
}

static void what_does_not_fit_is_counted(void) {
    static bk_given_token tokens[GIVEN_MAX + 10U];
    static char text[(2U * (GIVEN_MAX + 10U)) + 1U];
    memset(text, 'a', sizeof(text) - 1U);
    for (uint32_t index = 0; index < GIVEN_MAX + 10U; index += 1) {
        tokens[index] = (bk_given_token){2U * index, (2U * index) + 1U, 5};
    }
    world self;
    world_open(&self, text, false);
    const bk_given_answer answer = {.version = self.document->version,
        .range = {.start = 0, .end = sizeof(text) - 1U},
        .tokens = tokens,
        .count = GIVEN_MAX + 10U};
    uint32_t left_out = 0;
    TEST_CHECK(bk_given_set(&self.given, &answer, &left_out) == BK_OK);
    TEST_CHECK(left_out == 10);
    TEST_CHECK(world_count(&self) == GIVEN_MAX);
    const uint64_t version = self.given.version;
    bk_given_clear(&self.given);
    TEST_CHECK(self.given.version > version);
    TEST_CHECK(world_count(&self) == 0);
    world_close(&self);
}

static void random_steps_are_as_the_painting(void) {
    static uint8_t actions[ACTIONS_MAX];
    for (uint64_t seed = 1; seed <= SEEDS; seed += 1) {
        test_random random = {.state = seed};
        for (uint32_t at = 0; at < ACTIONS_MAX; at += 1) {
            actions[at] = (uint8_t)(test_random_next(&random) >> 8U);
        }
        given_model_run(actions, ACTIONS_MAX);
    }
}

int main(void) {
    static const test_case cases[] = {
        TEST_CASE(one_edit_is_as_in_monaco),
        TEST_CASE(a_complex_edit),
        TEST_CASE(parts_of_the_text_take_the_place_of_others),
        TEST_CASE(what_is_over_a_token_cuts_it),
        TEST_CASE(a_line_with_many),
        TEST_CASE(a_letter_at_an_end_is_of_one_token),
        TEST_CASE(a_break_cuts_a_token_unless_it_keeps_lines),
        TEST_CASE(a_late_answer_goes_through_what_it_missed),
        TEST_CASE(a_token_over_another_is_cut),
        TEST_CASE(what_does_not_fit_is_counted),
        TEST_CASE(random_steps_are_as_the_painting),
    };
    return test_run(cases, sizeof(cases) / sizeof(cases[0]));
}

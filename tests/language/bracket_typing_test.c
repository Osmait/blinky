#include "language/bracket_typing.h"

#include "base/stretches.h"
#include "blinky.h"
#include "edit/brackets.h"
#include "edit/colours.h"
#include "edit/tokens.h"
#include "language/bracket_pairs.h"
#include "language/bracket_world.h"
#include "rules/bracket_kinds.h"
#include "rules/grammar.h"
#include "rules/language.h"
#include "rules/names.h"
#include "test.h"
#include "text/app.h"
#include "text/document.h"
#include "text/reader.h"

#include <stdint.h>
#include <string.h>

static bracket_world self;

static uint32_t kind_of(const char *text) {
    const bk_name own = {.text = (const uint8_t *)text, .size = (uint32_t)strlen(text)};
    const uint32_t name = bk_names_find(&self.languages->names, own);
    const uint32_t kind = bk_bracket_kind_of(self.languages, 0, name);
    TEST_CHECK(kind != BK_BRACKET_NONE);
    return kind;
}

static bk_brackets_answer open_of(const char *close, uint32_t place, uint64_t *open) {
    const bk_reader reader = bk_document_reader(self.document);
    const bk_brackets_question question = {
        .reader = &reader, .tokens = &self.editor.tokens, .kind = kind_of(close), .place = place};
    return self.pairs.index.open_of(self.pairs.index.context, &question, open);
}

static bk_brackets_answer unmatched_after(const char *open, uint32_t place) {
    const bk_reader reader = bk_document_reader(self.document);
    const bk_brackets_question question = {
        .reader = &reader, .tokens = &self.editor.tokens, .kind = kind_of(open), .place = place};
    return self.pairs.index.unmatched_after(self.pairs.index.context, &question);
}

static void what_typing_asks(void) {
    bracket_world_open(&self, "{ ( [ ) } } )", 100);
    TEST_CHECK(bracket_world_run(&self));
    uint64_t open = 99;
    TEST_CHECK(open_of("]", 6, &open) == BK_BRACKETS_YES && open == 4);
    // The `)` leaves it without closing: its pair ends there.
    TEST_CHECK(open_of("]", 7, &open) == BK_BRACKETS_NO);
    TEST_CHECK(open_of(")", 7, &open) == BK_BRACKETS_YES && open == 2);
    TEST_CHECK(open_of("}", 7, &open) == BK_BRACKETS_YES && open == 0);
    TEST_CHECK(open_of("}", 11, &open) == BK_BRACKETS_NO);
    TEST_CHECK(unmatched_after("{", 0) == BK_BRACKETS_YES);
    TEST_CHECK(unmatched_after("{", 10) == BK_BRACKETS_YES);
    TEST_CHECK(unmatched_after("{", 11) == BK_BRACKETS_NO);
    TEST_CHECK(unmatched_after("(", 13) == BK_BRACKETS_NO);
    TEST_CHECK(unmatched_after("(", 12) == BK_BRACKETS_YES);
    TEST_CHECK(unmatched_after("[", 0) == BK_BRACKETS_NO);
    bracket_world_close(&self);
}

// It does not answer about lines that nobody read, or about other tokens.
static void what_it_does_not_know(void) {
    bracket_world_open(&self, "(\n(\n(\n)", 100);
    uint64_t open = 99;
    TEST_CHECK(open_of(")", 1, &open) == BK_BRACKETS_UNKNOWN);
    uint32_t lines = 2;
    TEST_CHECK(!bk_colours_run(&self.colours, &lines));
    TEST_CHECK(open_of(")", 3, &open) == BK_BRACKETS_YES && open == 2);
    TEST_CHECK(open_of(")", 5, &open) == BK_BRACKETS_UNKNOWN);
    TEST_CHECK(unmatched_after("(", 0) == BK_BRACKETS_UNKNOWN);
    TEST_CHECK(bracket_world_run(&self));
    TEST_CHECK(unmatched_after("(", 0) == BK_BRACKETS_NO);
    // The lines below an edit wait for their colours.
    app_edit(self.document, 1, 1, " ");
    TEST_CHECK(open_of(")", 6, &open) == BK_BRACKETS_UNKNOWN);
    TEST_CHECK(open_of(")", 1, &open) == BK_BRACKETS_YES && open == 0);
    TEST_CHECK(bracket_world_run(&self));
    TEST_CHECK(open_of(")", 6, &open) == BK_BRACKETS_YES && open == 5);
    const bk_tokens other = {.source = BK_TOKENS_NONE, .is_complete = true};
    const bk_reader reader = bk_document_reader(self.document);
    const bk_brackets_question question = {
        .reader = &reader, .tokens = &other, .kind = kind_of(")"), .place = 6};
    TEST_CHECK(self.pairs.index.open_of(self.pairs.index.context, &question, &open) ==
               BK_BRACKETS_UNKNOWN);
    TEST_CHECK(self.pairs.index.unmatched_after(self.pairs.index.context, &question) ==
               BK_BRACKETS_UNKNOWN);
    bracket_world_close(&self);
}

// The tokens of the app are of now, but it did not say yet which lines have others.
static void given_tokens_that_nobody_told(void) {
    bracket_world_open(&self, "()", 100);
    static const bk_token plain = {
        .start = 0, .language = 0, .kind = BK_CODE_PLAIN, .has_brackets = true};
    static const uint32_t line_first[2] = {0, 1};
    self.editor.tokens = (bk_tokens){.source = BK_TOKENS_GIVEN,
        .version = self.document->version,
        .tokens = &plain,
        .line_first = line_first,
        .lines_count = 1,
        .is_complete = true};
    bk_bracket_pairs_reset(&self.pairs, 0, &self.editor.tokens);
    TEST_CHECK(bracket_world_run(&self));
    uint64_t open = 99;
    TEST_CHECK(open_of(")", 1, &open) == BK_BRACKETS_YES && open == 0);
    app_edit(self.document, 1, 1, " ");
    self.editor.tokens.version = self.document->version;
    TEST_CHECK(open_of(")", 1, &open) == BK_BRACKETS_UNKNOWN);
    TEST_CHECK(unmatched_after("(", 0) == BK_BRACKETS_UNKNOWN);
    bk_bracket_pairs_given(&self.pairs, (bk_stretch){.start = 0, .end = 1});
    TEST_CHECK(open_of(")", 1, &open) == BK_BRACKETS_YES && open == 0);
    TEST_CHECK(unmatched_after("(", 0) == BK_BRACKETS_NO);
    bracket_world_close(&self);
}

// A line without tokens is plain for the tree, and nobody knows its brackets: a command has to ask
// for them, as it does without the tree.
static void a_line_before_it_has_no_tokens(void) {
    bracket_world_open(&self, "(\n'('\n)", 100);
    static const bk_token given[2] = {
        {.language = 0, .has_brackets = true}, {.language = 0, .has_brackets = true}};
    static const uint32_t line_first[4] = {0, 1, 1, 2};
    self.editor.tokens = (bk_tokens){.source = BK_TOKENS_GIVEN,
        .version = self.document->version,
        .tokens = given,
        .line_first = line_first,
        .lines_count = 3};
    bk_bracket_pairs_reset(&self.pairs, 0, &self.editor.tokens);
    TEST_CHECK(bracket_world_run(&self));
    uint64_t open = 99;
    TEST_CHECK(open_of(")", 6, &open) == BK_BRACKETS_UNKNOWN);
    TEST_CHECK(open == 99);
    bracket_world_close(&self);
}

int main(void) {
    const test_case cases[] = {TEST_CASE(what_typing_asks), TEST_CASE(what_it_does_not_know),
        TEST_CASE(given_tokens_that_nobody_told), TEST_CASE(a_line_before_it_has_no_tokens)};
    return test_run(cases, sizeof(cases) / sizeof(cases[0]));
}

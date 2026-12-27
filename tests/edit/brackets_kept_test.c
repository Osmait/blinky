#include "edit/brackets_kept.h"

#include "base/result.h"
#include "base/tree_nodes.h"
#include "base/units.h"
#include "edit/brackets.h"
#include "edit/brackets_model.h"
#include "edit/tokens.h"
#include "rules/bracket_kinds.h"
#include "test.h"
#include "text/app.h"
#include "text/blocks.h"
#include "text/document.h"
#include "text/edit.h"
#include "text/reader.h"
#include "text/room.h"

#include <stdbool.h>
#include <stddef.h>
#include <stdint.h>
#include <string.h>

// Every line is one plain token: only a text without colours keeps its answers.
static const bk_tokens tokens_none = {.source = BK_TOKENS_NONE};

// Edits made by chance, with questions between some of them. The kept answers are the ones of the
// model, which reads all the text each time.

typedef struct kept_world {
    brackets_base base;
    bk_document *document;
    test_random random;
    uint32_t line_bytes_max;
    uint32_t known; // Answers that needed no reading.
    uint32_t read;
} kept_world;

static void kept_edit(kept_world *self) {
    static const char *const texts[] = {"(", ")", "()", "(x)", "[]", "({})", "x", "xx", "\n", "",
        "(]", ")(", "[", "]", "()\n()", "xxxxxxxxxx"};
    const bk_reader reader = bk_document_reader(self->document);
    const uint32_t size = bk_reader_end(&reader).of[BK_SUM_BYTES];
    const uint32_t choice = test_random_next(&self->random) % 16U;
    bk_answer answer;
    if (choice < 2U) {
        const bk_result result = choice == 0 ? bk_document_undo(self->document, &answer)
                                             : bk_document_redo(self->document, &answer);
        TEST_CHECK(result == BK_OK || result == BK_NOTHING_TO_DO);
        return;
    }
    const uint32_t start = test_random_next(&self->random) % (size + 1U);
    const uint32_t left = size - start;
    uint32_t gone = choice < 6U ? test_random_next(&self->random) % 4U : 0U;
    if (gone > left) gone = left;
    const char *text = texts[test_random_next(&self->random) % (sizeof(texts) / sizeof(texts[0]))];
    if (size + strlen(text) >= BRACKETS_TEXT_MAX) return;
    app_edit(self->document, start, start + gone, text);
}

static void kept_ask(kept_world *self) {
    static const char *const opens[] = {"(", "[", "{"};
    static brackets_model expected;
    static char chars[BRACKETS_TEXT_MAX + 1U];
    const bk_reader reader = bk_document_reader(self->document);
    const uint32_t size = bk_reader_end(&reader).of[BK_SUM_BYTES];
    TEST_CHECK(bk_reader_copy(&reader, (bk_byte){0}, (uint8_t *)chars, size) == size);
    chars[size] = 0;
    brackets_model_read(&expected, chars, self->line_bytes_max);
    const char *open = opens[test_random_next(&self->random) % 3U];
    const uint32_t name = brackets_base_name(&self->base, open);
    const uint32_t kind = bk_bracket_kind_of(
        self->base.languages, self->base.brackets.language, name);
    bk_brackets *brackets = &self->base.brackets;
    if (bk_brackets_kept_find(&brackets->kept, &reader, kind).is_known) {
        self->known += 1;
    } else {
        self->read += 1;
    }
    bk_tokens_ask ask = {.tokens = &tokens_none, .document = self->document};
    bk_brackets_last last = {.is_known = false};
    for (uint32_t time = 0; time < 4U; time += 1) {
        const uint32_t place = time == 0 ? 0 : test_random_next(&self->random) % (size + 1U);
        TEST_CHECK(bk_brackets_unmatched_after(brackets, &reader, &ask, name, place, &last) ==
                   brackets_model_unmatched_after(&expected, open[0], place));
    }
}

static void kept_run(kept_world *self, const char *chars, uint32_t steps) {
    self->document = app_document(&self->base.memory, chars, 4U * BRACKETS_TEXT_MAX);
    bk_brackets_kept_follow(&self->base.brackets.kept, self->document);
    kept_ask(self);
    for (uint32_t step = 0; step < steps; step += 1) {
        const uint32_t edits = test_random_next(&self->random) % 4U;
        for (uint32_t edit = 0; edit < edits; edit += 1) kept_edit(self);
        kept_ask(self);
    }
    bk_brackets_kept_leave(&self->base.brackets.kept);
    TEST_CHECK(bk_document_destroy(self->document) == BK_OK);
}

// In half of the texts a line is soon too long for its brackets, and in the others there are as
// many brackets inside of others as the stack has room for.
static void kept_answers_are_right_after_edits(void) {
    for (uint32_t is_deep = 0; is_deep < 2U; is_deep += 1) {
        kept_world self = {.random = {.state = 29U + is_deep},
            .line_bytes_max = is_deep == 0 ? 12U : BRACKETS_TEXT_MAX};
        brackets_base_open(&self.base, self.line_bytes_max, "plaintext");
        for (uint32_t round = 0; round < 120U; round += 1) {
            char chars[BRACKETS_TEXT_MAX] = "(x)\n[x]\n{x}\n)";
            const uint32_t depth = BK_BRACKETS_DEPTH_MAX - (round % 4U);
            for (uint32_t at = 0; at < depth && is_deep == 1U; at += 1) {
                chars[at] = '(';
                chars[depth + at] = ')';
                chars[(size_t)2U * depth] = 0;
            }
            kept_run(&self, chars, 40);
        }
        // The two ways are tried.
        TEST_CHECK(self.known > 500U);
        TEST_CHECK(self.read > 500U);
        brackets_base_close(&self.base);
    }
}

// A pair in the middle of others that are as deep as the stack is text.
static void a_pair_that_is_too_deep_is_not_kept(void) {
    kept_world self = {.random = {.state = 3}, .line_bytes_max = BRACKETS_TEXT_MAX};
    brackets_base_open(&self.base, BRACKETS_TEXT_MAX, "plaintext");
    char chars[BRACKETS_TEXT_MAX] = "";
    const uint32_t depth = BK_BRACKETS_DEPTH_MAX - 2U;
    for (uint32_t at = 0; at < depth; at += 1) {
        chars[at] = '(';
        chars[depth + at] = ')';
    }
    self.document = app_document(&self.base.memory, chars, 4U * BRACKETS_TEXT_MAX);
    bk_brackets_kept *kept = &self.base.brackets.kept;
    bk_brackets_kept_follow(kept, self.document);
    for (uint32_t round = 0; round < 3U; round += 1) kept_ask(&self);
    for (uint32_t pair = 0; pair < 5U; pair += 1) {
        app_edit(self.document, depth + pair, depth + pair, "()");
        for (uint32_t round = 0; round < 3U; round += 1) kept_ask(&self);
    }
    bk_brackets_kept_leave(kept);
    TEST_CHECK(bk_document_destroy(self.document) == BK_OK);
    brackets_base_close(&self.base);
}

int main(void) {
    static const test_case cases[] = {
        TEST_CASE(kept_answers_are_right_after_edits),
        TEST_CASE(a_pair_that_is_too_deep_is_not_kept),
    };
    return test_run(cases, sizeof(cases) / sizeof(cases[0]));
}

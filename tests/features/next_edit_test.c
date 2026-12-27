#include "features/next_edit.h"

#include "base/arena.h"
#include "base/result.h"
#include "base/units.h"
#include "features/edit_piece.h"
#include "features/suggestions.h"
#include "test.h"
#include "text/app.h"
#include "text/blocks.h"
#include "text/change.h"
#include "text/document.h"
#include "text/reader.h"

#include <stdalign.h>
#include <stdbool.h>
#include <stddef.h>
#include <stdint.h>
#include <stdio.h>
#include <string.h>

#define TEXT_MAX 1024U
#define MEMORY_BYTES (1U << 22U)

static alignas(BK_ARENA_ALIGNMENT_BYTES_MAX) uint8_t memory[MEMORY_BYTES];

typedef struct edit_world {
    app_memory app;
    bk_document *document;
    bk_next_edit next;
    uint64_t version; // Of the commands, as the test counts them.
} edit_world;

static void edit_open(edit_world *self, const char *text) {
    self->app = (app_memory){.allocations = 0};
    self->document = app_document(&self->app, text, 1U << 16U);
    const bk_next_edit_limits limits = {.pieces = 32, .text_bytes = 512, .lines = 64};
    bk_arena arena = bk_arena_open(memory, sizeof(memory));
    self->next = bk_next_edit_create(&arena, &limits);
    self->version = 1;
}

static void edit_close(edit_world *self) {
    TEST_CHECK(bk_document_destroy(self->document) == BK_OK);
    TEST_CHECK(self->app.alive == 0);
}

// Suggests other text for a part of the document.
static bool edit_set(edit_world *self, uint32_t start, const char *old, const char *with) {
    app_memory app = {.allocations = 0};
    bk_document *sides[2] = {app_document(&app, old, 4096), app_document(&app, with, 4096)};
    const bk_reader reader = bk_document_reader(self->document);
    const bk_reader original = bk_document_reader(sides[0]);
    const bk_reader modified = bk_document_reader(sides[1]);
    const bk_next_edit_question question = {.reader = &reader,
        .start = {start},
        .original = &original,
        .modified = &modified,
        .version = self->version,
        .steps_max = UINT64_MAX};
    const bool fits = bk_next_edit_set(&self->next, &question);
    TEST_CHECK(bk_document_destroy(sides[0]) == BK_OK);
    TEST_CHECK(bk_document_destroy(sides[1]) == BK_OK);
    return fits;
}

static void edit_change(edit_world *self, uint32_t start, uint32_t end, const char *with) {
    const bk_reader before = bk_document_reader(self->document);
    bk_change change = {.start = bk_reader_place(&before, (bk_byte){start}),
        .end_old = bk_reader_place(&before, (bk_byte){end})};
    app_edit(self->document, start, end, with);
    const bk_reader after = bk_document_reader(self->document);
    change.end_new = bk_reader_place(&after, (bk_byte){start + (uint32_t)strlen(with)});
    self->version += 1U;
    bk_next_edit_follow(&self->next, &after, &change, self->version);
}

// The text with all the pieces that are left.
static void text_after(const edit_world *self, char *text) {
    const bk_reader reader = bk_document_reader(self->document);
    const uint32_t bytes = bk_reader_end(&reader).of[BK_SUM_BYTES];
    uint32_t from = 0;
    uint32_t size = 0;
    for (uint32_t index = 0; index < self->next.count; index += 1) {
        const bk_suggestion_edit *edit = &self->next.pieces[index].edit;
        TEST_CHECK(from <= edit->start.at && edit->start.at <= edit->end.at);
        TEST_CHECK(size + (edit->start.at - from) + edit->text.size < TEXT_MAX);
        (void)bk_reader_copy(
            &reader, (bk_byte){from}, (uint8_t *)&text[size], edit->start.at - from);
        size += edit->start.at - from;
        if (edit->text.size > 0) memcpy(&text[size], edit->text.text, edit->text.size);
        size += edit->text.size;
        from = edit->end.at;
    }
    TEST_CHECK(from <= bytes && size + (bytes - from) < TEXT_MAX);
    (void)bk_reader_copy(&reader, (bk_byte){from}, (uint8_t *)&text[size], bytes - from);
    text[size + (bytes - from)] = '\0';
}

static void after_is(const edit_world *self, const char *expected) {
    static char text[TEXT_MAX];
    text_after(self, text);
    if (strcmp(text, expected) != 0) (void)fprintf(stderr, "%s\nand not\n%s\n", text, expected);
    TEST_CHECK(strcmp(text, expected) == 0);
}

static void piece_is(const edit_world *self, uint32_t start, uint32_t end, const char *text) {
    TEST_CHECK(self->next.count == 1);
    const bk_suggestion_edit *edit = &self->next.pieces[0].edit;
    TEST_CHECK(edit->start.at == start && edit->end.at == end);
    TEST_CHECK(edit->text.size == strlen(text));
    TEST_CHECK(edit->text.size == 0 || memcmp(edit->text.text, text, edit->text.size) == 0);
}

static void pieces_of_an_edit(void) {
    static edit_world self;
    edit_open(&self, "let one = 1;\nlet two = 2;\nlet six = 6;\n");
    TEST_CHECK(edit_set(&self, 0, "let one = 1;\nlet two = 2;\nlet six = 6;\n",
        "let uno = 1;\nlet two = 2;\nlet seis = 6;\n"));
    TEST_CHECK(self.next.count == 2);
    after_is(&self, "let uno = 1;\nlet two = 2;\nlet seis = 6;\n");
    edit_change(&self, 17, 20, "dos");
    TEST_CHECK(self.next.count == 2 && !self.next.is_typed);
    after_is(&self, "let uno = 1;\nlet dos = 2;\nlet seis = 6;\n");
    edit_change(&self, 4, 7, "uno");
    TEST_CHECK(self.next.count == 1 && self.next.is_typed);
    after_is(&self, "let uno = 1;\nlet dos = 2;\nlet seis = 6;\n");
    edit_change(&self, 30, 33, "x");
    TEST_CHECK(self.next.count == 0);
    edit_close(&self);
}

// `reshapeInlineEdit`.
static void one_piece(void) {
    static edit_world self;
    edit_open(&self, "a\nb\n");
    // Lines that go in before a line with text are lines after the one before.
    TEST_CHECK(edit_set(&self, 0, "a\nb\n", "a\nx\ny\nb\n"));
    piece_is(&self, 1, 1, "\nx\ny");
    // The first line has none before.
    TEST_CHECK(edit_set(&self, 0, "a\nb\n", "x\na\nb\n"));
    piece_is(&self, 0, 0, "x\n");
    // Only letters that go in, and only letters that go out.
    TEST_CHECK(edit_set(&self, 0, "a\nb\n", "a\nbcd\n"));
    piece_is(&self, 3, 3, "cd");
    edit_close(&self);
    // The breaks that both start with are of lines that do not change (#665).
    edit_open(&self, "let a = 1;\n    \nb");
    TEST_CHECK(edit_set(&self, 11, "    ", "return x"));
    piece_is(&self, 11, 15, "return x");
    TEST_CHECK(edit_set(&self, 10, "\n    ", "\nreturn x"));
    piece_is(&self, 11, 15, "return x");
    edit_close(&self);
    edit_open(&self, "getSizeOf();\n");
    TEST_CHECK(edit_set(&self, 0, "getSizeOf();\n", "getSize();\n"));
    piece_is(&self, 7, 9, "");
    TEST_CHECK(edit_set(&self, 0, "getSizeOf();\n", "getSizeOf();\n"));
    TEST_CHECK(self.next.count == 0);
    edit_close(&self);
}

static void nobody_wants_it(void) {
    static edit_world self;
    edit_open(&self, "one two");
    TEST_CHECK(edit_set(&self, 4, "two", "2"));
    for (uint32_t times = 0; times < BK_NEXT_EDIT_COMMANDS_MAX; times += 1) {
        edit_change(&self, 0, 0, "a");
        TEST_CHECK(self.next.count == 1);
    }
    edit_change(&self, 0, 0, "a");
    TEST_CHECK(self.next.count == 0);
    edit_close(&self);
}

static void too_much(void) {
    static edit_world self;
    static char large[600];
    memset(large, 'a', sizeof(large) - 1U);
    edit_open(&self, "one");
    TEST_CHECK(edit_set(&self, 0, "one", "two"));
    TEST_CHECK(!edit_set(&self, 0, "one", large));
    TEST_CHECK(self.next.count == 0);
    large[512] = '\0';
    TEST_CHECK(edit_set(&self, 0, "one", large));
    TEST_CHECK(self.next.count == 1);
    edit_close(&self);
}

static void text_by_chance(test_random *random, char *text, uint32_t size) {
    static const char letters[] = "ab \n";
    for (uint32_t at = 0; at < size; at += 1) {
        text[at] = letters[test_random_next(random) % (sizeof(letters) - 1U)];
    }
    text[size] = '\0';
}

// What is left always gives the same text as before: doing a part of it changes nothing, and what
// is done somewhere else is in both.
static void by_chance(void) {
    static char text[64];
    static char with[64];
    static char expected[TEXT_MAX];
    test_random random = {.state = 20261223};
    static edit_world self;
    for (uint32_t round = 0; round < 2000; round += 1) {
        text_by_chance(&random, text, (uint32_t)(test_random_next(&random) % 40U));
        text_by_chance(&random, with, (uint32_t)(test_random_next(&random) % 40U));
        edit_open(&self, text);
        TEST_CHECK(edit_set(&self, 0, text, with));
        after_is(&self, with);
        while (self.next.count > 0) {
            // Does the next letter of a piece, or takes out the first one of what it takes out.
            const uint32_t index = test_random_next(&random) % self.next.count;
            const bk_edit_piece piece = self.next.pieces[index];
            const uint32_t start = piece.edit.start.at + piece.prefix;
            const uint32_t left = piece.edit.text.size - piece.prefix - piece.suffix;
            text_after(&self, expected);
            if (left > 0) {
                const char next[] = {(char)piece.edit.text.text[piece.prefix], '\0'};
                edit_change(&self, start, start, next);
            } else {
                edit_change(&self, start, start + 1U, "");
            }
            after_is(&self, expected);
        }
        after_is(&self, with);
        edit_close(&self);
    }
}

int main(void) {
    static const test_case cases[] = {
        TEST_CASE(pieces_of_an_edit),
        TEST_CASE(one_piece),
        TEST_CASE(nobody_wants_it),
        TEST_CASE(too_much),
        TEST_CASE(by_chance),
    };
    return test_run(cases, sizeof(cases) / sizeof(cases[0]));
}

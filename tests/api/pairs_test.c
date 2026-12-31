// The pairs of an app that writes the letters by itself. Only with `blinky.h`, as one.
#define BLK_UNSTABLE
#include "blinky.h"

#include "blinky_grammars.h"
#include "test.h"
#include "text/app.h"

#include <stddef.h>
#include <stdint.h>
#include <string.h>

typedef struct world {
    app_memory memory;
    blk_document *document;
    blk_editor *editor;
    blk_languages *languages;
} world;

static void world_open(world *self, const char *text) {
    *self = (world){.document = NULL};
    const blk_allocator allocator = app_allocator(&self->memory);
    const blk_document_options document = {.size = sizeof(document),
        .allocator = allocator,
        .text = (const uint8_t *)text,
        .text_bytes = strlen(text),
        .text_bytes_max = 4096};
    TEST_CHECK(blk_document_create(&document, &self->document) == BLK_OK);
    const blk_editor_options options = {
        .size = sizeof(options), .allocator = allocator, .document = self->document};
    TEST_CHECK(blk_editor_create(&options, &self->editor) == BLK_OK);
    const blk_grammar *grammar = blk_grammar_cpp();
    TEST_CHECK(blk_languages_create(&allocator, &grammar, 1, &self->languages) == BLK_OK);
    TEST_CHECK(blk_editor_language_set(self->editor, self->languages, 0) == BLK_OK);
}

static void world_close(world *self) {
    blk_editor_destroy(self->editor);
    blk_languages_destroy(self->languages);
    TEST_CHECK(blk_document_destroy(self->document) == BLK_OK);
    TEST_CHECK(self->memory.alive == 0);
}

static void text_is(const world *self, const char *expected) {
    uint8_t buffer[64];
    uint64_t size = 0;
    TEST_CHECK(blk_text_read(blk_document_text(self->document), 0, buffer, sizeof(buffer), &size) ==
               BLK_OK);
    TEST_CHECK(size == strlen(expected) && memcmp(buffer, expected, (size_t)size) == 0);
}

static uint32_t pair_typed_at(
    const world *self, uint64_t place, const char *letter, blk_piece *close) {
    uint32_t does = 9;
    const blk_piece text = {.text = (const uint8_t *)letter, .text_bytes = strlen(letter)};
    TEST_CHECK(blk_editor_pair_typed(self->editor, place, text, 0, &does, close) == BLK_OK);
    TEST_CHECK((does == BLK_PAIR_CLOSES) == (close->text_bytes > 0));
    return does;
}

/// An app that writes the letters by itself asks what each one does, and says what it closed.
static void the_pairs_of_who_writes_the_letters(void) {
    world self;
    world_open(&self, "f\n() abc\n");
    blk_editor *editor = self.editor;
    blk_piece close = {.text = NULL};
    TEST_CHECK(pair_typed_at(&self, 1, "(", &close) == BLK_PAIR_CLOSES);
    TEST_CHECK(close.text_bytes == 1 && close.text[0] == ')');
    TEST_CHECK(pair_typed_at(&self, 1, "a", &close) == BLK_PAIR_DOES_NOTHING);
    TEST_CHECK(pair_typed_at(&self, 5, "(", &close) == BLK_PAIR_DOES_NOTHING);
    // Nobody closed the one that is there.
    TEST_CHECK(pair_typed_at(&self, 3, ")", &close) == BLK_PAIR_DOES_NOTHING);
    blk_range pair = {.start = 0};
    TEST_CHECK(blk_editor_pair_deleted(editor, 3, &pair) == BLK_NOTHING_TO_DO);
    // It answers for a place, and the cursors stay where they are.
    blk_selection now = {.anchor = 9};
    TEST_CHECK(blk_editor_selections(editor, &now, 1) == 1 && now.cursor == 0);

    const blk_edit edit = {.start = 1, .end = 1, .text = (const uint8_t *)"()", .text_bytes = 2};
    const blk_command command = {.size = sizeof(command), .edits = &edit, .count = 1};
    TEST_CHECK(blk_document_edit(self.document, &command, NULL) == BLK_OK);
    const blk_selection inside = {.anchor = 2, .cursor = 2};
    TEST_CHECK(blk_editor_select(editor, &inside, 1, NULL) == BLK_OK);
    const blk_range wrote = {.start = 1, .end = 3};
    TEST_CHECK(blk_editor_pairs_count(editor) == 0);
    TEST_CHECK(blk_editor_pair_closed(editor, 2, wrote) == BLK_OK);
    TEST_CHECK(blk_editor_pairs_count(editor) == 1);
    TEST_CHECK(pair_typed_at(&self, 2, ")", &close) == BLK_PAIR_GOES_OVER);
    TEST_CHECK(blk_editor_pair_deleted(editor, 2, &pair) == BLK_OK);
    TEST_CHECK(pair.start == 1 && pair.end == 3);
    // Out of the pair, the editor forgets it.
    const blk_selection out = {.anchor = 0, .cursor = 0};
    TEST_CHECK(blk_editor_select(editor, &out, 1, NULL) == BLK_OK);
    TEST_CHECK(blk_editor_pairs_count(editor) == 0);
    TEST_CHECK(blk_editor_pair_deleted(editor, 2, &pair) == BLK_NOTHING_TO_DO);
    text_is(&self, "f()\n() abc\n");
    world_close(&self);
}

static void a_wrong_question_about_pairs(void) {
    world self;
    world_open(&self, "f()\n\xC3\xA9");
    blk_editor *editor = self.editor;
    const blk_piece letter = {.text = (const uint8_t *)"((", .text_bytes = 1};
    const blk_piece two = {.text = letter.text, .text_bytes = 2};
    const blk_piece none = {.text = NULL};
    uint32_t does = 9;
    blk_piece close = {.text = NULL};
    TEST_CHECK(blk_editor_pair_typed(editor, 99, letter, 0, &does, &close) == BLK_INVALID);
    TEST_CHECK(blk_editor_pair_typed(editor, 5, letter, 0, &does, &close) == BLK_INVALID);
    TEST_CHECK(blk_editor_pair_typed(editor, 0, two, 0, &does, &close) == BLK_INVALID);
    TEST_CHECK(blk_editor_pair_typed(editor, 0, none, 0, &does, &close) == BLK_INVALID);
    TEST_CHECK(blk_editor_pair_typed(editor, 0, letter, 1, &does, &close) == BLK_UNSUPPORTED);
    TEST_CHECK(does == 9);
    blk_range pair = {.start = 0};
    TEST_CHECK(blk_editor_pair_deleted(editor, 5, &pair) == BLK_INVALID);
    TEST_CHECK(blk_editor_pair_deleted(editor, 99, &pair) == BLK_INVALID);
    static const blk_range wrong[] = {{2, 3}, {1, 2}, {1, 4}, {1, 99}, {3, 1}};
    for (uint32_t index = 0; index < sizeof(wrong) / sizeof(wrong[0]); index += 1) {
        TEST_CHECK(blk_editor_pair_closed(editor, 2, wrong[index]) == BLK_INVALID);
    }
    world_close(&self);
}

int main(void) {
    static const test_case cases[] = {
        TEST_CASE(the_pairs_of_who_writes_the_letters),
        TEST_CASE(a_wrong_question_about_pairs),
    };
    return test_run(cases, sizeof(cases) / sizeof(cases[0]));
}

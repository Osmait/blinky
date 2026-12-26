#include "edit/pair_at.h"

#include "base/arena.h"
#include "base/memory.h"
#include "base/result.h"
#include "blinky.h"
#include "blinky_grammars.h"
#include "edit/closing.h"
#include "edit/cursor.h"
#include "edit/editor.h"
#include "rules/grammar.h"
#include "rules/language.h"
#include "rules/names.h"
#include "test.h"
#include "text/app.h"
#include "text/document.h"

#include <stdbool.h>
#include <stddef.h>
#include <stdint.h>
#include <stdlib.h>
#include <string.h>

#define TEXT_MAX 256U

typedef struct world {
    app_memory memory;
    bk_languages *languages;
    bk_document *document;
    void *place;
    uint64_t bytes;
    bk_editor editor;
} world;

// An editor of plain text: its brackets close, and quotes surround a selection.
static void world_open_with(
    world *self, const char *chars, uint32_t closed_max, uint32_t line_bytes_max) {
    self->memory = (app_memory){.allocations = 0};
    const blk_grammar *grammars[] = {blk_grammar_plaintext()};
    const blk_allocator allocator = app_allocator(&self->memory);
    TEST_CHECK(bk_languages_create(&allocator, grammars, 1, &self->languages) == BK_OK);
    self->document = app_document(&self->memory, chars, TEXT_MAX);
    const bk_editor_options options = {.document = self->document,
        .cursors_max = 4,
        .edits_max = 16,
        .text_bytes_max = 64,
        .undo_groups_max = 8,
        .undo_selections_max = 16,
        .line_bytes_max = line_bytes_max,
        .pattern_ways_max = 1024,
        .pattern_marks_words = 256,
        .closed_max = closed_max,
        .compose_bytes_max = 256,
        .settings = {.tab_size = 4,
            .indent_size = 4,
            .cursors_limit = 4,
            .page_size = 2,
            .is_inserting_spaces = true,
            .is_merging_overlaps = true,
            .auto_indent = BK_LEVEL_FULL}};
    bk_arena arena = bk_arena_measure();
    (void)bk_editor_create(&arena, &options);
    self->bytes = arena.used_bytes;
    self->place = aligned_alloc(64, (size_t)((self->bytes + 63U) / 64U * 64U));
    TEST_CHECK(self->place != NULL);
    arena = bk_arena_open(self->place, self->bytes);
    self->editor = bk_editor_create(&arena, &options);
    bk_arena_seal(&arena);
    const bk_name name = {.text = (const uint8_t *)"plaintext", .size = 9};
    bk_editor_language(&self->editor, self->languages, bk_languages_find(self->languages, name));
}

static void world_open(world *self, const char *chars, uint32_t closed_max) {
    world_open_with(self, chars, closed_max, 64);
}

static void world_close(world *self) {
    bk_closed_clear(&self->editor);
    bk_memory_allow(self->place, self->bytes);
    free(self->place);
    TEST_CHECK(bk_document_destroy(self->document) == BK_OK);
    bk_languages_destroy(self->languages);
}

static bk_spot spot(uint32_t column) {
    return (bk_spot){.line = {0}, .column = column};
}

static bk_pair_typed typed_at(world *self, uint32_t column, const char *letter) {
    const bk_name text = {.text = (const uint8_t *)letter, .size = (uint32_t)strlen(letter)};
    bk_pair_typed typed;
    TEST_CHECK(bk_pair_typed_at(&self->editor, spot(column), text, false, &typed) == BK_OK);
    return typed;
}

static void a_letter_closes_in_a_place(void) {
    world self;
    world_open(&self, "a b", 4);
    const bk_pair_typed typed = typed_at(&self, 1, "(");
    TEST_CHECK(typed.does == BK_PAIR_CLOSES);
    TEST_CHECK(typed.close.size == 1 && typed.close.text[0] == ')');
    TEST_CHECK(typed_at(&self, 2, "(").does == BK_PAIR_DOES_NOTHING); // Before a letter.
    TEST_CHECK(typed_at(&self, 1, ")").does == BK_PAIR_DOES_NOTHING);
    world_close(&self);
}

/// The cursors of the editor, and what it asked its tokens, are as before.
static void the_cursors_stay(void) {
    world self;
    world_open(&self, "a b", 4);
    const bk_selection both[] = {
        {.anchor = spot(0), .place = spot(1)}, {.anchor = spot(3), .place = spot(3)}};
    TEST_CHECK(bk_editor_select(&self.editor, both, 2).result == BK_OK);
    TEST_CHECK(typed_at(&self, 3, "[").does == BK_PAIR_CLOSES);
    bk_selection range;
    TEST_CHECK(!bk_pair_deleted_at(&self.editor, spot(1), &range));
    TEST_CHECK(self.editor.cursors.count == 2);
    for (uint32_t index = 0; index < 2; index += 1) {
        const bk_cursor wanted = bk_cursor_of(both[index]);
        TEST_CHECK(bk_cursor_is_same(&self.editor.cursors.cursors[index], &wanted));
    }
    TEST_CHECK(!self.editor.ask.has_need);
    world_close(&self);
}

static void what_was_closed_is_known(void) {
    world self;
    world_open(&self, "a()", 4);
    bk_selection range;
    TEST_CHECK(typed_at(&self, 2, ")").does == BK_PAIR_DOES_NOTHING);
    TEST_CHECK(!bk_pair_deleted_at(&self.editor, spot(2), &range));
    bk_pair_closed_at(&self.editor, spot(3), 1, 1);
    TEST_CHECK(self.editor.closed.count == 1);
    TEST_CHECK(typed_at(&self, 2, ")").does == BK_PAIR_GOES_OVER);
    TEST_CHECK(bk_pair_deleted_at(&self.editor, spot(2), &range));
    TEST_CHECK(range.anchor.column == 1 && range.place.column == 3);
    world_close(&self);
}

int main(void) {
    static const test_case cases[] = {
        TEST_CASE(a_letter_closes_in_a_place),
        TEST_CASE(the_cursors_stay),
        TEST_CASE(what_was_closed_is_known),
    };
    return test_run(cases, sizeof(cases) / sizeof(cases[0]));
}

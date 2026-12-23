#include "edit/editor_world.h"

#include "base/arena.h"
#include "base/memory.h"
#include "base/result.h"
#include "edit/cursor.h"
#include "edit/editor.h"
#include "test.h"
#include "text/app.h"
#include "text/document.h"
#include "text/reader.h"

#include <stdbool.h>
#include <stddef.h>
#include <stdint.h>
#include <stdlib.h>

void editor_world_open(
    editor_world *self, const char *text, uint32_t edits_max, uint32_t text_bytes_max) {
    self->memory = (app_memory){.allocations = 0};
    self->document = app_document(&self->memory, text, EDITOR_WORLD_TEXT);
    const bk_editor_options options = {.document = self->document,
        .cursors_max = EDITOR_WORLD_CURSORS,
        .edits_max = edits_max,
        .text_bytes_max = text_bytes_max,
        .undo_groups_max = 8,
        .undo_selections_max = 16,
        .line_bytes_max = EDITOR_WORLD_LINE,
        .pattern_ways_max = 1024,
        .pattern_marks_words = 256,
        .closed_max = 4,
        .compose_bytes_max = 256,
        .find_bytes_max = EDITOR_WORLD_FIND,
        .links_max = EDITOR_WORLD_LINKS,
        .settings = {.tab_size = 4,
            .indent_size = 4,
            .cursors_limit = EDITOR_WORLD_CURSORS,
            .page_size = 2,
            .is_inserting_spaces = true,
            .is_merging_overlaps = true}};
    bk_arena arena = bk_arena_measure();
    (void)bk_editor_create(&arena, &options);
    self->bytes = arena.used_bytes;
    self->place = aligned_alloc(64, (size_t)((self->bytes + 63U) / 64U * 64U));
    TEST_CHECK(self->place != NULL);
    arena = bk_arena_open(self->place, self->bytes);
    self->editor = bk_editor_create(&arena, &options);
    bk_arena_seal(&arena);
}

void editor_world_close(editor_world *self) {
    bk_editor_leave(&self->editor);
    bk_memory_allow(self->place, self->bytes);
    free(self->place);
    TEST_CHECK(bk_document_destroy(self->document) == BK_OK);
}

bk_selection editor_world_range(
    uint32_t line, uint32_t column, uint32_t to_line, uint32_t to_column) {
    return (bk_selection){.anchor = {.line = {line}, .column = column},
        .place = {.line = {to_line}, .column = to_column}};
}

void editor_world_select(
    editor_world *self, uint32_t line, uint32_t column, uint32_t to_line, uint32_t to_column) {
    const bk_selection selection = editor_world_range(line, column, to_line, to_column);
    (void)bk_editor_select(&self->editor, &selection, 1);
}

void editor_world_check(editor_world *self, uint32_t index, bk_selection wanted) {
    bk_selection selections[EDITOR_WORLD_CURSORS] = {0};
    const uint32_t count = bk_editor_selections(&self->editor, selections, EDITOR_WORLD_CURSORS);
    TEST_CHECK(index < count);
    TEST_CHECK(bk_spot_is_same(selections[index].anchor, wanted.anchor));
    TEST_CHECK(bk_spot_is_same(selections[index].place, wanted.place));
}

void editor_world_text(const editor_world *self, const char *wanted) {
    const bk_reader reader = bk_document_reader(self->document);
    app_text_check(&reader, wanted);
}

#include "edit/snippet_world.h"

#include "base/arena.h"
#include "base/memory.h"
#include "base/result.h"
#include "edit/editor.h"
#include "edit/tokens.h"
#include "test.h"
#include "text/app.h"
#include "text/document.h"

#include <stdbool.h>
#include <stddef.h>
#include <stdint.h>
#include <stdlib.h>

#define TEXT_MAX 65536U
#define CURSORS_MAX 16U

void snippet_world_open(snippet_world *self, const char *text) {
    self->memory = (app_memory){.allocations = 0};
    self->document = app_document(&self->memory, text, TEXT_MAX);
    const bk_editor_options options = {.document = self->document,
        .cursors_max = CURSORS_MAX,
        .edits_max = 64,
        .text_bytes_max = 4096,
        .undo_groups_max = 8,
        .undo_selections_max = 64,
        .line_bytes_max = 256,
        .pattern_ways_max = 1024,
        .pattern_marks_words = 1024,
        .closed_max = 4,
        .compose_bytes_max = 256,
        .snippets = {.markers_max = 512, .text_bytes_max = 16384},
        .settings = {.tab_size = 4,
            .indent_size = 4,
            .cursors_limit = CURSORS_MAX,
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
    // As inside of a command.
    self->editor.ask = (bk_tokens_ask){.tokens = &self->editor.tokens, .document = self->document};
}

void snippet_world_close(snippet_world *self) {
    bk_editor_leave(&self->editor);
    bk_memory_allow(self->place, self->bytes);
    free(self->place);
    TEST_CHECK(bk_document_destroy(self->document) == BK_OK);
}

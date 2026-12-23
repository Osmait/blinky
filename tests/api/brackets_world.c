#include "api/brackets_world.h"

#define BLK_UNSTABLE
#include "blinky.h"

#include "api/view_world.h"
#include "blinky_grammars.h"
#include "test.h"
#include "text/app.h"

#include <stddef.h>

blk_document_brackets_options brackets_world_options(brackets_world *self) {
    return (blk_document_brackets_options){.size = sizeof(blk_document_brackets_options),
        .allocator = app_allocator(&self->world.memory),
        .colours = self->colours,
        .document = self->world.document};
}

void brackets_world_run(brackets_world *self) {
    TEST_CHECK(blk_document_colours_run(self->colours, 1000) == 1);
    TEST_CHECK(blk_document_brackets_run(self->brackets, 1000) == 1);
}

void brackets_world_open(brackets_world *self, const char *text) {
    view_world_open(&self->world, text, NULL);
    const blk_allocator allocator = app_allocator(&self->world.memory);
    const blk_grammar *const grammars[] = {blk_grammar_typescript()};
    TEST_CHECK(blk_languages_create(&allocator, grammars, 1, &self->languages) == BLK_OK);
    const blk_document_colours_options colours = {.size = sizeof(colours),
        .allocator = allocator,
        .languages = self->languages,
        .document = self->world.document};
    TEST_CHECK(blk_document_colours_create(&colours, &self->colours) == BLK_OK);
    const blk_document_brackets_options options = brackets_world_options(self);
    TEST_CHECK(blk_document_brackets_create(&options, &self->brackets) == BLK_OK);
    blk_editor *editor = self->world.editor;
    TEST_CHECK(blk_editor_language_set(editor, self->languages, 0) == BLK_OK);
    TEST_CHECK(blk_editor_colours_set(editor, self->colours) == BLK_OK);
    TEST_CHECK(blk_editor_brackets_set(editor, self->brackets) == BLK_OK);
    blk_editor_focus_set(editor, 1);
    brackets_world_run(self);
}

void brackets_world_close(brackets_world *self) {
    blk_editor *editor = self->world.editor;
    TEST_CHECK(blk_editor_brackets_set(editor, NULL) == BLK_OK);
    TEST_CHECK(blk_editor_colours_set(editor, NULL) == BLK_OK);
    TEST_CHECK(blk_editor_language_set(editor, NULL, BLK_LANGUAGE_UNKNOWN) == BLK_OK);
    blk_document_brackets_destroy(self->brackets);
    blk_document_colours_destroy(self->colours);
    blk_languages_destroy(self->languages);
    view_world_close(&self->world);
}

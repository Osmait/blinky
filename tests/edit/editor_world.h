// One editor over one document, for the tests of the small commands.

#pragma once

#include "edit/cursor.h"
#include "edit/editor.h"
#include "text/app.h"
#include "text/document.h"

#include <stdint.h>

#define EDITOR_WORLD_TEXT 512U
#define EDITOR_WORLD_CURSORS 4U
#define EDITOR_WORLD_LINE 64U
#define EDITOR_WORLD_LINKS 8U
#define EDITOR_WORLD_FIND 32U

typedef struct editor_world {
    app_memory memory;
    bk_document *document;
    void *place;
    uint64_t bytes;
    bk_editor editor;
} editor_world;

void editor_world_open(
    editor_world *self, const char *text, uint32_t edits_max, uint32_t text_bytes_max);
void editor_world_close(editor_world *self);

/// Puts one cursor there, in lines and bytes from zero.
void editor_world_select(
    editor_world *self, uint32_t line, uint32_t column, uint32_t to_line, uint32_t to_column);

/// Stops unless cursor `index` has that selection.
void editor_world_check(editor_world *self, uint32_t index, bk_selection wanted);

/// Stops unless the text is that one.
void editor_world_text(const editor_world *self, const char *wanted);

bk_selection editor_world_range(
    uint32_t line, uint32_t column, uint32_t to_line, uint32_t to_column);

// An editor over a text, for the tests of what a snippet does to it.
#pragma once

#include "edit/editor.h"
#include "text/app.h"
#include "text/document.h"

#include <stdint.h>

typedef struct snippet_world {
    app_memory memory;
    bk_document *document;
    void *place;
    uint64_t bytes;
    bk_editor editor;
} snippet_world;

void snippet_world_open(snippet_world *self, const char *text);
void snippet_world_close(snippet_world *self);

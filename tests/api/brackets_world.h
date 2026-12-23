// An app with a view, and the brackets and the colours of a text of TypeScript.
#pragma once

#define BLK_UNSTABLE
#include "blinky.h"

#include "api/view_world.h"

typedef struct brackets_world {
    view_world world;
    blk_languages *languages;
    blk_document_colours *colours;
    blk_document_brackets *brackets;
} brackets_world;

blk_document_brackets_options brackets_world_options(brackets_world *self);

/// The editor has all of it, and the focus. Every line is known.
void brackets_world_open(brackets_world *self, const char *text);
void brackets_world_close(brackets_world *self);

/// Colours and reads the lines that are left.
void brackets_world_run(brackets_world *self);

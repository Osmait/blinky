// An editor over a text in TypeScript, with its line colours and the brackets of its document, for
// the tests of small cases.
#pragma once

#include "edit/colours.h"
#include "edit/editor.h"
#include "edit/tokens.h"
#include "language/bracket_match.h"
#include "language/bracket_pairs.h"
#include "rules/grammar.h"
#include "text/app.h"
#include "text/document.h"

#include <stdbool.h>
#include <stdint.h>

#define WORLD_TEXT_MAX (1U << 20U)
#define WORLD_CURSORS_MAX 128U

typedef struct bracket_world {
    app_memory memory;
    bk_languages *languages;
    bk_document *document;
    void *place;
    uint64_t place_bytes;
    bk_colours colours;
    bk_editor editor;
    bk_bracket_pairs pairs; // Of the tokens of the editor.
    bk_bracket_match match;
} bracket_world;

/// The text is plain until somebody runs the pairs: no line is known.
void bracket_world_open(bracket_world *self, const char *text, uint32_t brackets_max);
void bracket_world_close(bracket_world *self);

/// Colours the whole text and reads its brackets. Whether they had room.
bool bracket_world_run(bracket_world *self);

/// How many brackets the tree has.
uint32_t bracket_world_count(bracket_world *self);

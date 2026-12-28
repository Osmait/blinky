// A document with one of each object of `blinky.h`, for a test that goes over all of its calls.
#pragma once

#define BLK_UNSTABLE
#include "blinky.h"

#include "api/view_world.h"

#include <stdint.h>

typedef struct whole_world {
    view_world world; // The document, its editor and its view.
    blk_languages *languages;
    blk_lexer *lexer;
    blk_document_colours *colours;
    blk_document_brackets *brackets;
    blk_document_indents *indents;
    blk_given *given;
    blk_decorations *decorations;
    blk_mark decoration;
    blk_finding *finding;
    blk_folds *folds;
    blk_picks *picks;
    blk_completion *completion;
    blk_formatting *formatting;
    blk_signatures *signatures;
    blk_suggestions *suggestions;
    blk_next_edit *next_edit;
    blk_diff *diff;
    blk_smaller *smaller;
    blk_sticky *sticky;
} whole_world;

/// `one (two)` and a line break, with a finding that is open in the editor.
void whole_world_open(whole_world *self);
void whole_world_close(whole_world *self);

blk_allocator whole_world_allocator(whole_world *self);
const blk_text *whole_world_text(const whole_world *self);

/// Types a `.`, and answers what it asks with one proposal, `abc`, which is shown.
void whole_world_propose(whole_world *self);

// A document with its folds, for the tests.
#pragma once

#include "language/folds.h"
#include "language/indents.h"
#include "text/app.h"
#include "text/document.h"

#include <stdbool.h>
#include <stdint.h>

typedef struct folds_world_options {
    uint32_t lines_max;
    uint32_t limit;
    uint32_t kept_max;
    uint32_t language; // Of `heads.h`.
    bool uses_given;
} folds_world_options;

typedef struct folds_world {
    app_memory memory;
    bk_document *document;
    bk_indents indents;
    bk_folds folds;
} folds_world;

/// Its address cannot change until it is closed, and there is one at a time.
void folds_world_open(folds_world *world, const char *text, const folds_world_options *options);
void folds_world_close(folds_world *world);

/// Every step, with a cursor in the first line.
void folds_world_settle(folds_world *world);

/// Checks which ranges there are, as `[1-5+ 2-3 7-9u]`: folded, open, and made by hand (`u`) or
/// recovered (`r`). The lines count from 0.
void folds_world_check(const folds_world *world, const char *expected);

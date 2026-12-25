// Two apps with the same text. One starts with little room for its colours, its brackets and its
// indentation, and reserves more on the way. The other one had all the room from its start, so it
// is the model: what the first one knows has to be what the second one says.
#pragma once

#define BLK_UNSTABLE
#include "blinky.h"

#include "text/app.h"

#include <stdbool.h>
#include <stdint.h>

typedef struct parts_app {
    app_memory memory;
    blk_languages *languages;
    blk_document *document;
    blk_editor *editor;
    blk_document_colours *colours;
    blk_document_brackets *brackets;
    blk_document_indents *indents;
    blk_folds *folds;
} parts_app;

/// Zero is the usual one of the library.
typedef struct parts_limits {
    uint64_t text_bytes_max;
    uint32_t lines_max; // Of the colours and of the indentation.
    uint32_t brackets_max;
} parts_limits;

void parts_open(parts_app *self, const char *text, uint64_t text_bytes, parts_limits limits);
void parts_close(parts_app *self);

/// Goes to the end of what each part has to do.
void parts_run(parts_app *self);

/// Whether a part has lines without room. All of its work has to be done.
bool parts_are_full(parts_app *self);

/// Every token, every bracket, how each line starts and each fold are the same in both.
void parts_check_same(parts_app *self, parts_app *model);

/// Runs what some bytes say over both apps, and compares them.
void parts_model_run(const uint8_t *data, uint32_t size_bytes);

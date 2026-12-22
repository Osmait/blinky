// The views of Monaco that `oracle/frames.mjs` wrote, one after another, with the same text, hints,
// hidden lines and decorations in a view of here.
#pragma once

#include "base/arena.h"
#include "json.h"
#include "text/app.h"
#include "text/document.h"
#include "text/marks.h"
#include "view/decorations.h"
#include "view/projection.h"
#include "view/scroll.h"

#include <stdint.h>
#include <stdio.h>

#define RECORDED_NARROW 10U
#define RECORDED_DECORATIONS_MAX 16U

// What a decoration paints, as the file says it.
#define RECORDED_LETTERS 1U
#define RECORDED_BACK 2U
#define RECORDED_BEFORE 4U
#define RECORDED_AFTER 8U
#define RECORDED_WHOLE 16U

typedef struct recorded_rows {
    FILE *file;
    json record;
    app_memory memory;
    bk_document *document;
    bk_projection projection;
    bk_decorations decorations; // Its look is its number, and a hint has the ones after them.
    uint32_t decorations_count;
    uint32_t bytes;
} recorded_rows;

void recorded_open(recorded_rows *self);

/// Goes to the next view, or false after the last one, which also closes the file.
bool recorded_next(recorded_rows *self);

/// A number inside of a list of the record, or of a list in it.
uint32_t recorded_number(const recorded_rows *self, uint32_t list, uint32_t at);
uint32_t recorded_member(const recorded_rows *self, uint32_t object, const char *key);

// The colours of the new lines of an edit, as if they were in the text: `tokenizeLinesAt` of
// Monaco. They start with the state of the line where they go.
#pragma once

#include "base/arena.h"
#include "edit/colours.h"
#include "features/edit_lines.h"

#include <stdbool.h>
#include <stdint.h>

/// Up to a byte of the new lines.
typedef struct bk_edit_colour {
    uint32_t end;
    uint32_t type; // Its name for the lexer, or `BK_INDEX_NONE`.
} bk_edit_colour;

typedef struct bk_edit_colours {
    bk_edit_colour *colours;
    uint32_t *starts; // The first one of each line, and one more after the last one.
    uint32_t max;     // With more, the last one of a line goes on.
    uint32_t lines_max;
    uint32_t lines; // The ones that it has.
} bk_edit_colours;

bk_edit_colours bk_edit_colours_create(bk_arena *arena, uint32_t max, uint32_t lines_max);

/// Colours the new lines. False if nobody knows the state yet, and then they have none.
bool bk_edit_colours_set(
    bk_edit_colours *self, bk_colours *colours, const bk_edit_lines *lines, uint32_t line);

/// The colours of some letters of one of the lines: the first one, and how many.
bk_edit_span bk_edit_colours_get(
    const bk_edit_colours *self, const bk_edit_lines *lines, uint32_t start, uint32_t end);

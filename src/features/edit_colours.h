// The colours of the new lines of an edit, as if they were in the text: `tokenizeLinesAt` of
// Monaco. They start with the state of the line where they go.
#pragma once

#define BLK_UNSTABLE
#include "blinky.h"

#include "base/arena.h"
#include "edit/colours.h"
#include "features/edit_lines.h"
#include "text/reader.h"

#include <stdbool.h>
#include <stdint.h>

/// Up to a byte of the new lines. Its type may be `BK_INDEX_NONE`.
typedef blk_next_edit_colour bk_edit_colour;

typedef struct bk_edit_colours {
    bk_edit_colour *colours;
    uint32_t *starts; // The first one of each line, and one more after the last one.
    uint32_t max;     // With more, the last one of a line goes on.
    uint32_t lines_max;
    uint32_t lines; // The ones that it has.
} bk_edit_colours;

bk_edit_colours bk_edit_colours_create(bk_arena *arena, uint32_t max, uint32_t lines_max);

/// The line that the new ones take the place of, or the one after the last one of the text.
typedef struct bk_edit_before {
    bk_colours *colours;
    const bk_reader *reader; // Of the document of the colours.
    uint32_t line;
    uint8_t *room; // For the last line of the text.
    uint32_t room_bytes;
} bk_edit_before;

/// The state before it. False if nobody knows it yet.
bool bk_edit_colours_before(const bk_edit_before *before, uint32_t *state);

/// Colours the new lines, from that state. False if they have more than there is room for, and then
/// they have none.
bool bk_edit_colours_set(
    bk_edit_colours *self, bk_colours *colours, const bk_edit_lines *lines, uint32_t state);

/// The colours of some letters of one of the lines: the first one, and how many.
bk_edit_span bk_edit_colours_get(
    const bk_edit_colours *self, const bk_edit_lines *lines, uint32_t start, uint32_t end);

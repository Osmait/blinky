// The lines that an edit changes, as they are and as they would be: `InlineEditWithChanges` of
// Monaco. A line where nothing goes out and nothing comes in is not one of them, even if the edit
// touches one of its ends.
#pragma once

#include "base/arena.h"
#include "features/edit_piece.h"
#include "rules/names.h"
#include "text/reader.h"

#include <stdbool.h>
#include <stdint.h>

typedef struct bk_edit_lines_limits {
    uint32_t pieces;
    uint32_t lines;
    uint32_t text_bytes; // Of the new lines, with what does not change in them.
} bk_edit_lines_limits;

/// What a piece writes, in the text of the new lines.
typedef struct bk_edit_span {
    uint32_t start;
    uint32_t end;
} bk_edit_span;

typedef struct bk_edit_lines {
    bk_edit_lines_limits limits;
    uint32_t
        first; // The first line of the document that goes out, or before which the new ones go.
    uint32_t old_count;
    uint32_t new_count;
    uint32_t text_bytes;
    uint8_t *text;
    uint32_t *starts;      // Of each new line, and one more after the last one and its break.
    bk_edit_span *changes; // One for each piece. It may start or end out of the new lines.
} bk_edit_lines;

/// Over an arena that measures it only counts.
bk_edit_lines bk_edit_lines_create(bk_arena *arena, const bk_edit_lines_limits *limits);

/// The lines of some pieces, one at least, that go from the first one to the last one. False if
/// they do not fit, and then there are none.
bool bk_edit_lines_set(
    bk_edit_lines *self, const bk_reader *reader, const bk_edit_piece *pieces, uint32_t count);

/// One of the new lines, without its break.
bk_name bk_edit_lines_get(const bk_edit_lines *self, uint32_t line);

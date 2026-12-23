// One piece of an edit that a source suggests, and what is left of it while the text changes:
// `SingleUpdatedNextEdit` of Monaco. Typing what it says, or deleting what it takes out, does a
// part of it. Any other change that touches it means that the person wanted something else.
#pragma once

#include "features/suggestions.h"
#include "text/change.h"
#include "text/reader.h"

#include <stdbool.h>
#include <stdint.h>

typedef struct bk_edit_piece {
    bk_suggestion_edit edit;
    uint32_t prefix; // Bytes at the start of the edit that the text has already.
    uint32_t suffix; // The same at its end, without the ones of `prefix`.
} bk_edit_piece;

typedef enum bk_edit_piece_fate {
    BK_EDIT_PIECE_AWAY,   // The change was somewhere else.
    BK_EDIT_PIECE_NEARER, // It did a part of the piece.
    BK_EDIT_PIECE_LOST,
} bk_edit_piece_fate;

/// The text of the edit lives as long as the piece.
bk_edit_piece bk_edit_piece_make(const bk_reader *reader, const bk_suggestion_edit *edit);

/// After a change, with the new text.
bk_edit_piece_fate bk_edit_piece_follow(
    bk_edit_piece *self, const bk_reader *reader, const bk_change *change);

/// Whether nothing of it is left to do.
bool bk_edit_piece_is_done(const bk_edit_piece *self);

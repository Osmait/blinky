// The letters of one row, with its hints in the middle, and how each part of it is coloured. It
// reads the line that the projection has at hand: the one of the last `bk_projection_row`.
#pragma once

#include "edit/tokens.h"
#include "text/reader.h"
#include "view/projection.h"
#include "view/row_pieces.h"

#include <stdbool.h>
#include <stdint.h>

/// The colours of one row: where each one ends, in bytes of the row, and its type. Hints have
/// `BK_INDEX_NONE`, because they are no code.
typedef struct bk_row_tokens {
    uint32_t *ends;
    uint32_t *types;
    uint32_t count_max;
    uint32_t count;
    uint32_t left_out;
} bk_row_tokens;

/// Copies the first bytes of the row, only whole letters, and gives how many.
uint32_t bk_row_text_copy(
    const bk_projection *projection, const bk_view_row *row, uint8_t *to, uint32_t to_bytes);

/// Some letters of the row after a byte of it, or before it, as `bk_reader_chunk_after`. None at
/// its end, or at its start.
bk_chunk bk_row_text_chunk(
    const bk_projection *projection, const bk_view_row *row, uint32_t at, bool is_after);

/// From the tokens of the line to the ones of the first `bytes` of the row. When there is no room
/// for more, the last one goes on.
void bk_row_text_tokens(const bk_projection *projection, const bk_view_row *row,
    const bk_token *tokens, uint32_t tokens_count, uint32_t bytes, bk_row_tokens *to);

/// Adds how the hints of the row look, which is the `value` of each one: their letters, or their
/// room if they have none.
void bk_row_text_hints(
    const bk_projection *projection, const bk_view_row *row, uint32_t bytes, bk_row_pieces *to);

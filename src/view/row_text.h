// The letters of one row, with its hints in the middle, and how each part of it is coloured. It
// reads the line that the projection has at hand: the one of the last `bk_projection_row`.
#pragma once

#include "blinky.h"

#include "edit/tokens.h"
#include "language/given_tokens.h"
#include "text/reader.h"
#include "view/projection.h"
#include "view/row_pieces.h"

#include <stdbool.h>
#include <stdint.h>

/// The colours of one row: where each one ends, in bytes of the row, its type, and what was given
/// over it. Hints have `BK_INDEX_NONE`, because they are no code.
typedef struct bk_row_tokens {
    uint32_t *ends;
    uint32_t *types;
    bk_given_values *values;
    uint32_t count_max;
    uint32_t count;
    uint32_t left_out;
} bk_row_tokens;

/// Copies the first bytes of the row, only whole letters, and gives how many.
uint32_t bk_row_text_copy(
    const bk_projection *projection, const bk_view_row *row, uint8_t *to, uint32_t to_bytes);

/// How many bytes that is, without copying them.
uint32_t bk_row_text_fit(
    const bk_projection *projection, const bk_view_row *row, uint32_t bytes_max);

/// Some letters of the row after a byte of it, or before it, as `bk_reader_chunk_after`. None at
/// its end, or at its start.
bk_chunk bk_row_text_chunk(
    const bk_projection *projection, const bk_view_row *row, uint32_t at, bool is_after);

/// The letters of a row that `bk_row_text_copy` gave, to know where each one is on the screen. What
/// is measured is from the start of the text of the view, so it has `start_width` in it, and in the
/// units of the rules.
typedef struct bk_row_letters {
    const bk_projection *projection;
    const bk_view_row *row;
    const uint8_t *text;
    uint32_t bytes;
} bk_row_letters;

/// Where the letter that has a byte starts, or where the last one ends. A hint without letters goes
/// after its place. `is_rough` is set if some width is missing, and then the app is asked for it.
uint64_t bk_row_width_before(const bk_row_letters *letters, uint32_t at, bool *is_rough);

/// Where the last question about a row ended, for who goes to its right. It starts at zero.
typedef struct bk_row_near {
    uint64_t visible;
    uint64_t width;
    uint32_t asked;
    uint32_t at;
    uint32_t hint;
    uint32_t hint_end;
    bool is_there;
    bool is_rough;
} bk_row_near;

/// The same as `bk_row_width_before`, and it only measures from the last question of the same row.
/// One that is before it starts again.
uint64_t bk_row_width_near(
    const bk_row_letters *letters, uint32_t at, bk_row_near *near, bool *is_rough);

/// Where all of it ends, also what has no letters.
uint64_t bk_row_width(const bk_row_letters *letters, bool *is_rough);

/// The same, and it only measures from the last question of the same row.
uint64_t bk_row_width_rest(const bk_row_letters *letters, const bk_row_near *near, bool *is_rough);

/// The place between two letters that is closest to a width.
uint32_t bk_row_at_width(const bk_row_letters *letters, uint64_t width, bool *is_rough);

typedef blk_row_letter bk_row_letter;

/// Copies the letters from the one number `first` on, as many as fit, and gives how many there are
/// in all.
uint32_t bk_row_letters_copy(const bk_row_letters *letters, uint32_t first, bk_row_letter *to,
    uint32_t to_max, bool *is_rough);

/// The bytes of the line, without hints, that the first `bytes` of the row have. Empty if they are
/// only hints.
bk_row_range bk_row_text_range(
    const bk_projection *projection, const bk_view_row *row, uint32_t bytes);

/// The tokens of a line, or at least of what a row has of it.
typedef struct bk_line_tokens {
    const bk_token *tokens;
    const bk_given_values *values; // Or NULL, if nobody gave any.
    uint32_t count;
} bk_line_tokens;

/// From the tokens of the line to the ones of the first `bytes` of the row. When there is no room
/// for more, the last one goes on.
void bk_row_text_tokens(const bk_projection *projection, const bk_view_row *row,
    const bk_line_tokens *line, uint32_t bytes, bk_row_tokens *to);

/// Adds how the hints of the row look, which is the `value` of each one: their letters, or their
/// room if they have none. It gives a number that is another one if the widths that the app gave to
/// them are others, or zero if none has one.
uint64_t bk_row_text_hints(
    const bk_projection *projection, const bk_view_row *row, uint32_t bytes, bk_row_pieces *to);

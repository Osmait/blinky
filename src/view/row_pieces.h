// Cuts one row in pieces that are painted in one way: by its colours, by the blanks and the control
// characters that are shown, and by the marks over its letters. It is what `renderViewLine` of
// Monaco does before it writes HTML, and it only looks at what is given.
#pragma once

// The app has some of these types too.
#define BLK_UNSTABLE
#include "blinky.h"

#include "base/arena.h"

#include <stdbool.h>
#include <stdint.h>

/// Which blanks are shown: `renderWhitespace`.
typedef enum bk_blanks {
    BK_BLANKS_NONE = 0,
    BK_BLANKS_BOUNDARY, // All, but for a single space between two words.
    BK_BLANKS_SELECTED,
    BK_BLANKS_TRAILING,
    BK_BLANKS_ALL,
} bk_blanks;

/// Bytes of the row.
typedef blk_row_range bk_row_range;

/// What a mark does to the row. In this order, the ones in one place.
typedef enum bk_row_mark_kind {
    BK_ROW_MARK_WIDTH = 0, // Room without letters: a hint that only has a width.
    BK_ROW_MARK_BEFORE,    // Something before a place.
    BK_ROW_MARK_AFTER,     // Something after it.
    BK_ROW_MARK_TEXT,      // How the letters look.
} bk_row_mark_kind;

typedef struct bk_row_mark {
    bk_row_range range; // Empty, but for BK_ROW_MARK_TEXT.
    uint32_t look;      // Of the app.
    int32_t order;      // The higher ones go over the others.
    bk_row_mark_kind kind;
} bk_row_mark;

typedef struct bk_row_text {
    const uint8_t *text; // With its hints, and only whole letters.
    uint32_t bytes;
    const uint32_t *tokens;       // Where each one ends. The last one is the end of the row.
    uint32_t tokens_count;        // Zero if the row is empty.
    const bk_row_range *selected; // In order, and not one over another.
    uint32_t selected_count;
    bk_blanks blanks;
    bool is_control_shown;
    bool has_more; // Another row of the same line, or the part that is left out.
    // If there is no room for all the pieces, the ones that end up to this byte lose their colours
    // first, so that the ones after it have room.
    uint32_t join_before;
} bk_row_text;

#define BK_PIECE_BLANKS (1U << 0U)  // Show them.
#define BK_PIECE_CONTROL (1U << 1U) // A control character that has to be shown.
#define BK_PIECE_BEFORE (1U << 2U)  // The marks of this piece say what goes here, without letters.
#define BK_PIECE_AFTER (1U << 3U)
#define BK_PIECE_WIDTH (1U << 4U)
#define BK_PIECE_NO_TOKEN UINT32_MAX

/// `token` is which one it is, or `BK_PIECE_NO_TOKEN`: blanks and what is after the end.
typedef blk_row_piece bk_row_piece;

/// Memory for the pieces of some rows, one after another.
typedef struct bk_row_pieces {
    bk_row_piece *items;
    uint32_t *looks;    // The ones of each piece together, by their order.
    bk_row_mark *marks; // Of the row that somebody is adding.
    uint32_t *active;   // The marks over a place, by where they end.
    uint32_t items_max;
    uint32_t looks_max;
    uint32_t marks_max;
    uint32_t items_count;
    uint32_t looks_count;
    uint32_t marks_count;
    uint32_t left_out;       // Looks and pieces that did not fit, of all the rows.
    uint32_t items_left_out; // Only the pieces.
} bk_row_pieces;

typedef struct bk_row_pieces_limits {
    uint32_t items_max;
    uint32_t looks_max;
    uint32_t marks_max; // Of one row.
} bk_row_pieces_limits;

bk_row_pieces bk_row_pieces_create(bk_arena *arena, const bk_row_pieces_limits *limits);
void bk_row_pieces_clear(bk_row_pieces *pieces);

/// A mark of the next row. If there is no room it is left out, which is counted.
void bk_row_pieces_mark(bk_row_pieces *pieces, const bk_row_mark *mark);

/// Adds the pieces of a row with those marks, and gives how many. If there is no room for all, the
/// ones before `join_before` are joined in pieces without a token and without looks, but for the
/// ones that have a width that is not the one of their letters. If there is still no room, the last
/// one goes to the end of the row.
uint32_t bk_row_pieces_add(bk_row_pieces *pieces, const bk_row_text *row);

/// Whether there is room for some pieces that are together in another one.
bool bk_row_pieces_has_room(
    const bk_row_pieces *pieces, const bk_row_pieces *from, uint32_t first, uint32_t count);
/// Adds them, if there is.
void bk_row_pieces_copy(
    bk_row_pieces *pieces, const bk_row_pieces *from, uint32_t first, uint32_t count);

/// Whether the last `count` pieces of `pieces` are the same as some of another one.
bool bk_row_pieces_are_same(
    const bk_row_pieces *pieces, const bk_row_pieces *other, uint32_t first, uint32_t count);

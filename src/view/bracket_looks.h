// The colours of the brackets of a frame. A look says how deep a pair is, and another one that a
// bracket has no pair: `bracketPairColorization` of Monaco.
//
// They are not decorations, because one bracket gives another colour to all the ones below. The
// tree of the brackets is asked for a stretch of the text, and the rows of the frame take theirs
// from it. `docs/budgets/brackets.md` has the memory.
#pragma once

#include "base/arena.h"
#include "language/bracket_find.h"
#include "language/bracket_pairs.h"
#include "view/projection.h"
#include "view/row_pieces.h"

#include <stdbool.h>
#include <stdint.h>

#define BK_BRACKET_SEEN_MAX 256U

typedef struct bk_bracket_looks {
    bk_bracket_pairs *pairs;  // NULL if the brackets have no looks of their own.
    uint32_t look_first;      // Of a pair with none around it. The next one is for the next level.
    uint32_t looks_count;     // Then it starts again. Above zero.
    uint32_t look_unexpected; // Without a pair.
    int32_t order;
    bool by_kind; // `independentColorPoolPerBracketType`: only pairs that open the same count.
} bk_bracket_looks;

/// The brackets of a stretch of the text, for the rows of one frame, which go down.
typedef struct bk_bracket_seen {
    bk_bracket_looks looks;
    bk_bracket_mark *marks;
    uint32_t count;
    uint32_t next;    // The first one that the last row did not go over.
    uint32_t start;   // Of the stretch, in bytes.
    uint32_t end;     // The brackets that start before it, and end after the start, are here.
    uint32_t ahead;   // How much more than its row the next question asks for.
    uint64_t version; // Of the brackets.
    uint32_t asks;    // How many questions there were. Each one may use the room of the colours.
} bk_bracket_seen;

/// A row, with the letters that are painted.
typedef struct bk_bracket_row {
    const bk_projection *projection; // It has the line of the row at hand.
    const bk_view_row *row;
    uint32_t bytes; // Of the row, with its hints.
} bk_bracket_row;

bk_bracket_seen bk_bracket_seen_create(bk_arena *arena);

/// Before a frame, whose text may be another one.
void bk_bracket_seen_forget(bk_bracket_seen *seen);

/// Before the rows of a frame, each time that they are made. Nothing is asked yet. If they are made
/// again, the last answer is still there.
void bk_bracket_seen_open(bk_bracket_seen *seen, const bk_bracket_looks *looks);

/// The looks of the brackets of a row and where they are, as one number. Two rows with the same
/// letters and the same number are painted the same.
uint64_t bk_bracket_seen_number(bk_bracket_seen *seen, const bk_bracket_row *row);

/// Adds them to the marks of the next row of `pieces`. Gives the number of what it added, which is
/// not the one of before if the brackets changed since then.
uint64_t bk_bracket_seen_mark(
    bk_bracket_seen *seen, const bk_bracket_row *row, bk_row_pieces *pieces);

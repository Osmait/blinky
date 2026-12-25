// The rows of a view, for the commands that go by what is on the screen (D7). The view gives them,
// and the editor does not know it: without them, each line of the text is a row.
//
// A cursor belongs to the text. While a command goes by rows it is changed to one whose lines are
// rows and whose columns are bytes of a row with its hints, and then back to the text. What the
// text does not say is on which side of a cut or of a hint it was: its `aside`.
#pragma once

#include "edit/cursor.h"
#include "text/letters.h"

#include <stdbool.h>
#include <stdint.h>

/// To which side a place goes when it may be in two: at a cut or at a hint. `PositionAffinity`.
typedef enum bk_affinity {
    BK_AFFINITY_NONE,
    BK_AFFINITY_LEFT,
    BK_AFFINITY_RIGHT,
    BK_AFFINITY_LEFT_OF_HINT, // Only at a hint.
    BK_AFFINITY_RIGHT_OF_HINT,
} bk_affinity;

typedef struct bk_row {
    uint32_t line;   // Of the text.
    uint32_t bytes;  // With its hints, and without the blanks before it.
    uint32_t blanks; // Visible columns before it, if it is not the first one of its line.
    bool is_first;   // Of its line.
} bk_row;

/// The rows on the screen that are whole, the last one too.
typedef struct bk_rows_screen {
    uint32_t first;
    uint32_t last;
} bk_rows_screen;

/// A number of a row that does not exist counts as the last one, and a column past the end of a row
/// as its end.
typedef struct bk_rows {
    void *context;
    bk_letters_source text; // Of each row.
    uint32_t (*count)(void *context);
    bk_row (*row)(void *context, uint32_t row);
    /// `normalizePosition`: where the cursor stops if it wants to be there.
    bk_spot (*stop)(void *context, bk_spot spot, bk_affinity affinity);
    /// From the text to the rows and back. `aside` is zero for the usual side, and only the view
    /// knows what the others mean. One that is of no use any more counts as zero.
    bk_spot (*of_text)(void *context, bk_spot spot, uint32_t aside);
    bk_spot (*to_text)(void *context, bk_spot spot, uint32_t *aside);
    /// The closest line that is not hidden, from one on to the end or to the start, or
    /// `UINT32_MAX`.
    uint32_t (*line_seen)(void *context, uint32_t line, bool is_up);
    bk_rows_screen (*screen)(void *context);
    /// Counts the rows of the lines around one, so many to each side. The number of a row may
    /// change when somebody looks at a line, and `measures` too: what was done before is wrong.
    void (*measure)(void *context, uint32_t line, uint32_t around);
    uint64_t (*measures)(void *context);
    /// It changes when the rows do for some reason that is not the text, such as a fold.
    uint64_t (*version)(void *context);
    /// Whether the line of a row goes from right to left.
    bool (*is_from_right)(void *context, uint32_t row);
    /// Whether some row was measured without knowing how wide its letters are.
    bool (*is_rough)(void *context);
} bk_rows;

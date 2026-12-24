// One cursor: where its selection started, where it is now, and the visible columns it wants to
// keep when it goes up or down. The same as `SingleCursorState` of Monaco.
#pragma once

#include "base/units.h"

#include <stdbool.h>
#include <stdint.h>

/// A place inside of the editor: a line, and a byte of that line (D16).
typedef struct bk_spot {
    bk_line line;
    uint32_t column; // Bytes from the start of the line.
} bk_spot;

/// What a selection grows by when it is dragged: letters, whole words or whole lines.
typedef enum bk_start_kind {
    BK_START_LETTER,
    BK_START_WORD,
    BK_START_LINE,
} bk_start_kind;

/// A selection goes from `anchor`, which does not move, to `place`, where the cursor is. Both may
/// be the same.
typedef struct bk_selection {
    bk_spot anchor;
    bk_spot place;
} bk_selection;

typedef struct bk_cursor {
    bk_spot start_first; // What the selection started with: a range, for a word or a line.
    bk_spot start_last;
    bk_spot place;
    int32_t start_leftover; // Visible columns past `start_first` that it wants to keep.
    int32_t leftover;       // The same for `place`. Below zero when a tab took it further.
    bk_start_kind start_kind;
    // In a view, on which side of a cut or of a hint each one is (`rows.h`). Zero is the usual one,
    // and where it goes whenever the text moves it.
    uint32_t first_aside;
    uint32_t last_aside;
    uint32_t aside;
} bk_cursor;

/// Below zero if `a` is before `b`, zero if they are the same, above zero if it is after.
int32_t bk_spot_compare(bk_spot a, bk_spot b);

bool bk_spot_is_same(bk_spot a, bk_spot b);

/// The first and the last spot of a selection.
/// Adds a spot to a number that tells some spots from others.
uint64_t bk_spot_hash(uint64_t hash, bk_spot spot);

bk_spot bk_selection_first(const bk_selection *selection);
bk_spot bk_selection_last(const bk_selection *selection);

bool bk_selection_is_empty(const bk_selection *selection);

/// A cursor with this selection, as an app or a command gives it: of letters, without leftovers.
bk_cursor bk_cursor_of(bk_selection selection);

/// The selection of a cursor. When the cursor goes behind a word or a line that it started with,
/// the selection keeps all of it.
bk_selection bk_cursor_selection(const bk_cursor *cursor);

/// Whether it selects something, also when it started with a range and came back to it.
bool bk_cursor_has_selection(const bk_cursor *cursor);

/// `SingleCursorState.equals`: also what it started with, and the columns that it wants to keep.
bool bk_cursor_is_same(const bk_cursor *a, const bk_cursor *b);

/// The cursor at another spot. Selecting keeps where it started; otherwise it starts there again.
bk_cursor bk_cursor_moved(
    const bk_cursor *cursor, bool is_selecting, bk_spot spot, int32_t leftover);

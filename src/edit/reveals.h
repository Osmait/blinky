// What a command leaves on the screen. Each command of Monaco asks its view for something else: all
// the cursors, the last one added, or nothing. The editor only says it, and the view moves.
#pragma once

#include "edit/cursor.h"

#include <stdbool.h>
#include <stdint.h>

typedef struct bk_do bk_do;
typedef struct bk_editor bk_editor;

typedef enum bk_reveal_what {
    BK_REVEAL_NOTHING = 0,
    BK_REVEAL_CURSORS, // The place of the only cursor, or all the selections if they fit.
    BK_REVEAL_TOP,     // The place of the cursor that is above the others.
    BK_REVEAL_BOTTOM,
    BK_REVEAL_MAIN,      // The place of the main cursor.
    BK_REVEAL_SELECTION, // The whole selection of the main cursor, if it fits.
    BK_REVEAL_RANGE,     // `range`.
} bk_reveal_what;

typedef struct bk_reveal {
    bk_reveal_what what;
    bk_selection range;
    bool is_minimal;  // Without the rows around it: the person is looking at it already.
    bool is_centered; // In the center, if it is not seen already.
    bool is_vertical; // Nothing moves sideways.
} bk_reveal;

/// After a command that says nothing by itself, as the ones of snippets and occurrences do.
/// `is_changed` if the text or the cursors are others.
bk_reveal bk_reveal_after(const bk_editor *editor, const bk_do *command, bool is_changed);

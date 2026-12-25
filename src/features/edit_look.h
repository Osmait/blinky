// In which way an edit is shown, with the rules of Monaco (`_determineView`). It depends on what
// the edit does and on where the cursors are, and never on what is on the screen.
// `docs/budgets/next-edit.md` has the rules as a table.
#pragma once

#include "base/units.h"
#include "features/edit_lines.h"
#include "features/edit_piece.h"
#include "text/reader.h"

#include <stdbool.h>
#include <stdint.h>

typedef enum bk_edit_look {
    BK_EDIT_LOOK_INSERTION, // Its letters go in the row.
    BK_EDIT_LOOK_ROWS,      // It adds rows and changes none.
    BK_EDIT_LOOK_DELETION,  // What goes out has a mark, and nothing comes in.
    BK_EDIT_LOOK_WORDS,     // Each new word is under the old one.
    BK_EDIT_LOOK_LINES,     // The new lines are under the old ones.
    BK_EDIT_LOOK_BESIDE,    // The new lines are at the right of the old ones.
    // These are not for `bk_edit_look_of`.
    BK_EDIT_LOOK_MARK,  // Only that there is one.
    BK_EDIT_LOOK_PLACE, // It is only a place to go to.
    BK_EDIT_LOOK_LABEL, // What it does is told somewhere else.
} bk_edit_look;

/// `allowCodeShifting`: whether the text may move to leave room.
typedef enum bk_edit_shift {
    BK_EDIT_SHIFT_ALWAYS,
    BK_EDIT_SHIFT_ASIDE, // Only the rest of a row, and no rows.
    BK_EDIT_SHIFT_NEVER,
} bk_edit_shift;

typedef struct bk_edit_look_question {
    const bk_reader *reader;
    const bk_edit_piece *pieces; // From the first one in the text to the last one.
    const bk_edit_lines *lines;  // Of those pieces.
    uint32_t count;              // Of the pieces, one at least.
    bk_byte cursor;              // The main one.
    bk_edit_shift shift;
    bool goes_beside; // If both sides fit, and `renderSideBySide` lets it.
    bool is_rename;
} bk_edit_look_question;

bk_edit_look bk_edit_look_of(const bk_edit_look_question *question);

/// Whether what is left of an edit can still be shown in the way that it was. The way does not
/// change while a person writes it or moves the cursor.
bool bk_edit_look_holds(bk_edit_look look, const bk_edit_look_question *question);

/// The lines that the new text would cover, from `start` up to before `end`, when rows do not move.
/// With a cursor in one of them it goes beside.
bk_edit_span bk_edit_look_covers(bk_edit_look look, const bk_edit_lines *lines);

/// A word that changes, or several with what is between them.
typedef struct bk_edit_word {
    bk_byte start; // Of the document.
    bk_byte end;
    bk_edit_span text; // Of the text of the new lines.
} bk_edit_word;

/// The pieces up to the ends of their words, or up to the blanks around them if one of them would
/// only go in. `words` has room for all the pieces, and the ones that touch are one. How many.
uint32_t bk_edit_look_words(const bk_edit_look_question *question, bk_edit_word *words);

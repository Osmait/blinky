// What has to be painted to show an edit: a list of boxes, in pixels from the start of everything.
// Each way of `edit_look.h` has the geometry of its widget in Monaco. `docs/budgets/next-edit.md`
// says how much memory they have.
#pragma once

#define BLK_UNSTABLE
#include "blinky.h"

#include "base/arena.h"
#include "base/units.h"
#include "features/edit_colours.h"
#include "features/edit_lines.h"
#include "features/edit_look.h"
#include "features/edit_measure.h"
#include "rules/names.h"

#include <stdbool.h>
#include <stdint.h>

typedef enum bk_edit_box_kind {
    BK_EDIT_BOX_OLD,             // Around what goes out.
    BK_EDIT_BOX_OLD_LETTERS,     // The letters that go out.
    BK_EDIT_BOX_NEW,             // Around what comes in. What is under it is not seen.
    BK_EDIT_BOX_NEW_LETTERS,     // The letters that come in, behind them.
    BK_EDIT_BOX_TEXT,            // Letters of the new lines. None of them is a tab.
    BK_EDIT_BOX_TEXT_OLD,        // Letters of the document.
    BK_EDIT_BOX_COVER,           // Letters of the row that are painted in another place.
    BK_EDIT_BOX_ARROW,           // From a word to the new one.
    BK_EDIT_BOX_MARK,            // Something is suggested here.
    BK_EDIT_BOX_PLACE,           // Where to go, or where its label is. It has no width.
    BK_EDIT_BOX_FAR,             // Around the small window of an edit out of the screen.
    BK_EDIT_BOX_TEXT_FROM_RIGHT, // As the ones without it, but from right to left.
    BK_EDIT_BOX_TEXT_OLD_FROM_RIGHT,
    BK_EDIT_BOX_ARROW_FROM_RIGHT,
} bk_edit_box_kind;

/// `kind` is a `bk_edit_box_kind`. The colours are of who calls.
typedef blk_next_edit_box bk_edit_box;

/// What is on the screen of the view.
typedef struct bk_edit_screen {
    uint64_t top;
    uint32_t height; // Zero before the app knows it, and then nothing is seen.
    uint32_t left;
    uint32_t width;     // Of the text, without its bar.
    uint32_t width_all; // With it.
} bk_edit_screen;

/// Whether nothing of some rows is out of the screen.
bool bk_edit_screen_has_all(const bk_edit_screen *screen, uint64_t top, uint64_t bottom);

/// The same of one row. If it is higher than the screen, it has to take all of it.
bool bk_edit_screen_has_row(const bk_edit_screen *screen, uint64_t top, uint32_t height);

/// The room that the rows have to leave, which is of the app: a zone after a line, or a hint.
typedef struct bk_edit_room {
    uint32_t line; // The zone goes after it. `BK_INDEX_NONE` before all of them, or without room.
    uint32_t height;
    bk_byte place; // Of the hint.
    uint32_t width;
} bk_edit_room;

typedef struct bk_edit_boxes {
    bk_edit_box *boxes;
    bk_edit_word *words; // Room for them.
    uint32_t max;
    uint32_t words_max;
    uint32_t count;
    uint32_t left_out;
    bk_edit_room room;
} bk_edit_boxes;

/// Over an arena that measures it only counts.
bk_edit_boxes bk_edit_boxes_create(bk_arena *arena, uint32_t max, uint32_t pieces_max);

void bk_edit_boxes_clear(bk_edit_boxes *self);

/// One box more, or one more that is left out.
void bk_edit_boxes_add(bk_edit_boxes *self, const bk_edit_box *box);

typedef struct bk_edit_boxes_question {
    const bk_edit_look_question *edit;
    const bk_edit_screen *screen;
    bk_edit_look look;
    uint32_t narrow;                // Pixels of a letter.
    uint32_t tab;                   // Columns, for the indentation.
    const bk_edit_colours *colours; // Of the new lines, or NULL.
} bk_edit_boxes_question;

/// Whether the new lines fit beside the old ones: `fitsInsideViewport`.
bool bk_edit_boxes_fit(bk_edit_measure *measure, const bk_edit_boxes_question *question);

/// Adds the boxes of the edit in its place. A line that is folded has none.
void bk_edit_boxes_make(
    bk_edit_boxes *self, bk_edit_measure *measure, const bk_edit_boxes_question *question);

/// Only that there is something at a place. `BK_EDIT_BOX_MARK` is under its row, and
/// `BK_EDIT_BOX_PLACE` in it, or after its end.
void bk_edit_boxes_spot(bk_edit_boxes *self, bk_edit_measure *measure, bk_byte place,
    bk_edit_box_kind kind, bool is_at_end);

typedef enum bk_edit_text_side {
    BK_EDIT_TEXT_BY_RULES, // As any line of the view with these letters.
    BK_EDIT_TEXT_FROM_LEFT,
    BK_EDIT_TEXT_FROM_RIGHT,
} bk_edit_text_side;

/// Letters that are not in a row of the view.
typedef struct bk_edit_text {
    bk_name text;            // Of a whole line.
    uint32_t origin;         // Of its first byte, for who reads them.
    const bk_edit_span *own; // The ones that change, from `origin` on too, in order.
    uint32_t own_count;
    bk_edit_box_kind kind;     // Of the letters.
    bk_edit_box_kind own_kind; // Of what is behind the ones that change.
    uint32_t skip;             // The first bytes of it are not painted.
    uint64_t skip_width;       // Units of them.
    uint64_t top;
    uint32_t left; // Of the first letter that is painted.
    uint32_t height;
    uint32_t width_max; // What is not whole before it is not painted.
    // For who has rows in two directions.
    const bk_edit_colour *colours; // Its tokens, or none if nobody knows them.
    uint32_t colours_count;
    bk_edit_text_side side;
} bk_edit_text;

/// The end of what was measured from an axis: the boxes from `first` on are turned around, and
/// there is no axis any more. Nothing without one.
void bk_edit_boxes_turn(bk_edit_boxes *self, bk_edit_measure *measure, uint32_t first);

/// Without tabs. In rows of two directions, one box for the letters that go to one side.
void bk_edit_boxes_text(bk_edit_boxes *self, bk_edit_measure *measure, const bk_edit_text *text);

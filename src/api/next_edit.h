// An edit that a source suggests, as its parts of the API share it. `docs/budgets/next-edit.md` has
// its memory.
#pragma once

#define BLK_UNSTABLE
#include "blinky.h"

#include "base/users.h"
#include "edit/cursor.h"
#include "features/edit_boxes.h"
#include "features/edit_colours.h"
#include "features/edit_life.h"
#include "features/edit_lines.h"
#include "features/edit_look.h"
#include "features/edit_piece.h"
#include "features/next_edit.h"
#include "features/rename_guess.h"
#include "features/suggestions.h"
#include "text/document.h"
#include "text/reader.h"

#include <stdbool.h>
#include <stdint.h>

#define API_NEXT_EDIT_SIDES 2U // What goes out, and what comes in.

/// What it was made for, and is made again when any of them is another one.
typedef struct api_next_made {
    uint64_t version; // Of the text.
    uint32_t times;   // Of `api_next_edit`.
    bool is_done;
} api_next_made;

/// What is only there for an app that shows it.
typedef struct api_next_show {
    bk_edit_lines lines;
    bk_edit_boxes boxes;
    bk_edit_colours colours;
    api_next_made lines_made; // `is_done` if they fit.
    api_next_made colours_made;
    uint64_t colours_times; // Which ones of the editor.
    uint64_t colours_epoch; // Of the colours of the document, then.
    uint32_t colours_state; // Of the line before.
    // The way does not change while the edit is the same one, but for the width of the view.
    api_next_made look_made; // Without a version.
    bk_edit_look look;
    uint32_t look_flags;
    uint32_t look_width;
    // Where the small window is: the line of the cursor when the edit came.
    api_next_made far_made;
    uint32_t far_line;
} api_next_show;

/// One block of the allocator of the app, and two documents with it.
typedef struct api_next_edit {
    bk_next_edit inside;
    bk_rename_guess guess;
    bk_edit_life life;
    blk_allocator allocator;
    uint64_t size_bytes;
    blk_editor *editor;
    bk_users *used; // The one of `editor`.
    bk_document *sides[API_NEXT_EDIT_SIDES];
    uint8_t *copy;               // Of `text_bytes`: what goes out.
    blk_edit *edits;             // The pieces, as the app reads them.
    blk_edit *parts;             // The ones of the rename: first the names.
    bk_suggestion_edit *written; // One of each of these for each piece, to accept them.
    bk_spot *ends;
    uint32_t *order;
    api_next_show *show; // NULL without `boxes_max`.
    uint32_t times;      // It goes up with each edit that the app gives.
    uint32_t flags;      // BLK_OFFER_...
    bk_byte place;       // With BLK_OFFER_PLACE or BLK_OFFER_LABEL. Zero without them.
    bool wants_mark;     // As it was shown last.
    bool is_past_label;  // The person went to its label, and it is not told there any more.
    bool is_accepting;   // What changes the text now is the edit.
} api_next_edit;

api_next_edit *bk_api_next_edit(blk_next_edit *next_edit);

/// Where Tab goes: the edit, or the place where it is told.
typedef struct api_next_target {
    bk_byte start;
    bk_byte end;
    uint32_t line_first;
    uint32_t line_last;
} api_next_target;

/// Only while there is an edit.
api_next_target bk_api_next_target(const api_next_edit *self, const bk_reader *reader);

/// Whether the text of a piece has a line break.
bool bk_api_next_has_break(const bk_edit_piece *piece);

/// What decides what Tab does. Only while there is an edit, and with the editor after its text.
bk_edit_key_question bk_api_next_key(const api_next_edit *self);

/// The screen of a view that is settled.
bk_edit_screen bk_api_next_screen(blk_view *view);

/// Whether all of a target is on the screen of a view that is settled, out of any fold.
bool bk_api_next_is_seen(blk_view *view, const api_next_target *target);

/// The same for where it is now. False without a view, or if some width is missing.
bool bk_api_next_is_seen_now(const api_next_edit *self);

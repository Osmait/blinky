// What the objects of the app know of each other: an editor tells its view what it did, and a view
// reads its editor.
#pragma once

#define BLK_UNSTABLE
#include "blinky.h"

#include "edit/colours.h"
#include "edit/editor.h"
#include "language/bracket_pairs.h"
#include "view/decorations.h"
#include "view/layers.h"
#include "view/scroll.h"

#include <stdint.h>

/// What an app calls the colours of a document: one, with the memory that it asked for.
typedef struct api_colours {
    blk_allocator allocator;
    uint64_t memory_bytes;
    bk_colours colours;
    bk_bracket_pairs *brackets; // The ones that read these colours, or NULL.
} api_colours;

api_colours *bk_api_colours(blk_document_colours *colours);

bk_editor *bk_api_editor(blk_editor *editor);

/// The brackets inside of the ones of the app.
bk_bracket_pairs *bk_api_brackets(blk_document_brackets *brackets);

/// The brackets that an editor uses, or NULL.
bk_bracket_pairs *bk_api_editor_brackets(blk_editor *editor);

/// The view of an editor, or NULL.
blk_view *bk_api_editor_view(blk_editor *editor);
/// From now on this is its view, whose page has so many rows. NULL for none.
void bk_api_editor_view_set(blk_editor *editor, blk_view *view, uint32_t page_size);

/// Before a command of the editor, and after it: the view shows what the command leaves on the
/// screen, or goes back if nothing was done because some width is missing.
bk_scroll_state bk_api_view_before(blk_view *view);
void bk_api_view_after(blk_view *view, const bk_scroll_state *before, const bk_done *done);

/// The brackets of the editor are others: every row is painted again.
void bk_api_view_forget(blk_view *view);

/// The settings of the editor are others.
void bk_api_view_refresh(blk_view *view);

/// The decorations inside of the ones of the app, or NULL if they are of another document.
const bk_decorations *bk_api_decorations(
    const blk_decorations *decorations, const bk_document *document);

#define API_FINDING_LAYERS_MAX 4U
#define API_BRACKET_LAYERS_MAX 2U
_Static_assert(API_FINDING_LAYERS_MAX + API_BRACKET_LAYERS_MAX <= BK_LAYERS_MAX, "all of them fit");

/// What a box of find marks in the text of an editor. There is room for `API_FINDING_LAYERS_MAX`,
/// and it gives how many there are: none if the box is not open there.
uint32_t bk_api_finding_layers(
    const blk_finding *finding, const bk_editor *editor, bk_layer *layers);

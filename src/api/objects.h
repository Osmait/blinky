// What the objects of the app know of each other: an editor tells its view what it did, and a view
// reads its editor.
#pragma once

#define BLK_UNSTABLE
#include "blinky.h"

#include "edit/editor.h"
#include "view/decorations.h"
#include "view/layers.h"
#include "view/scroll.h"

#include <stdint.h>

bk_editor *bk_api_editor(blk_editor *editor);

/// The view of an editor, or NULL.
blk_view *bk_api_editor_view(blk_editor *editor);
/// From now on this is its view, whose page has so many rows. NULL for none.
void bk_api_editor_view_set(blk_editor *editor, blk_view *view, uint32_t page_size);

/// Before a command of the editor, and after it: the view shows what the command leaves on the
/// screen, or goes back if nothing was done because some width is missing.
bk_scroll_state bk_api_view_before(blk_view *view);
void bk_api_view_after(blk_view *view, const bk_scroll_state *before, const bk_done *done);

/// The settings of the editor are others.
void bk_api_view_refresh(blk_view *view);

/// The decorations inside of the ones of the app, or NULL if they are of another document.
const bk_decorations *bk_api_decorations(
    const blk_decorations *decorations, const bk_document *document);

/// What a box of find marks in the text of an editor. There is room for `BK_LAYERS_MAX`, and it
/// gives how many there are: none if the box is not open there.
uint32_t bk_api_finding_layers(
    const blk_finding *finding, const bk_editor *editor, bk_layer *layers);

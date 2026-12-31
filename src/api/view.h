// A view, as its parts of the API share it. `docs/budgets/view.md` has its memory.
#pragma once

#define BLK_UNSTABLE
#include "blinky.h"

#include "api/objects.h"
#include "base/users.h"
#include "edit/cursor.h"
#include "edit/editor.h"
#include "edit/reveals.h"
#include "language/bracket_match.h"
#include "language/given_tokens.h"
#include "text/marks.h"
#include "view/bracket_looks.h"
#include "view/cursor_rows.h"
#include "view/decorations.h"
#include "view/frame.h"
#include "view/layers.h"
#include "view/projection.h"
#include "view/row_guides.h"
#include "view/row_order.h"
#include "view/scroll.h"
#include "view/showing.h"
#include "view/widths.h"
#include "view/wrap_column.h"

#include <stdbool.h>
#include <stdint.h>

/// What has to be seen, and waits if some width is missing.
typedef struct api_wanted {
    bk_reveal_what what;
    bk_selection range; // Of BK_REVEAL_RANGE.
    bk_scroll_kind kind;
    bool is_minimal;
    bool is_mouse;
    bool is_vertical;
} api_wanted;

/// What was shown last. If some letters had no room for their width, the app forgets all of them
/// and asks for the frame again: the rows are other ones then, and it has to be shown again.
typedef struct api_shown {
    api_wanted wanted;
    uint32_t widest;   // Of the view, before it took anything of those letters.
    bool is_framed;    // It is in the last frame, and not in the next one.
    bool has_left_out; // The last frame had letters without room.
} api_shown;

/// Room for the brackets that are shown for the cursors.
typedef struct api_bracket_shows {
    bk_bracket_shown shown[BK_BRACKET_SHOWN_MAX];
    bk_mark_range ranges[2][2U * BK_BRACKET_SHOWN_MAX]; // The ones beside a cursor are the second.
    bk_bracket_pairs *pairs; // Where they were found, or NULL if nobody asked.
    uint64_t version;        // Of the pairs, then.
} api_bracket_shows;

/// What a view shows, which is destroyed after it.
enum {
    VIEW_USES_DECORATIONS = 0,
    VIEW_USES_FINDING = 1,
    VIEW_USES_ECHOES = 2,
    VIEW_USES_GIVEN = VIEW_USES_ECHOES + API_ECHO_PLACES,
    VIEW_USES_COUNT = VIEW_USES_GIVEN + BK_GIVEN_LAYERS,
};

/// One block of the allocator of the app: this, then its parts.
typedef struct api_view {
    bk_projection projection;
    bk_scroll scroll;
    bk_frames frames;
    bk_widths widths;
    bk_cursor_rows rows;
    blk_allocator allocator;
    uint64_t size_bytes;
    blk_editor *owner;
    bk_editor *editor; // The same one.
    const bk_decorations *decorations;
    const bk_given *given[BK_GIVEN_LAYERS]; // Or NULL.
    const blk_finding *finding;             // Or NULL.
    blk_echoes *echoes[API_ECHO_PLACES];    // Or NULL.
    blk_bracket_looks bracket_looks;
    api_bracket_shows shows;
    blk_view_settings settings; // Without its texts.
    bk_wrap_found wrap;
    api_wanted wanted;
    api_shown shown;
    bk_selection *selections; // One for each cursor.
    uint32_t *asides;         // The same.
    uint8_t *row_text;        // The letters of one row.
    bk_row_order order;       // Of the rows in two directions, if there is memory for it.
    bk_row_guides_room guides_room;
    uint32_t cursors_max;
    uint32_t row_bytes_max;
    uint32_t page_size;
    uint32_t forgets; // How many times all of its rows had to be painted again.
    bk_users users;   // Sticky lines.
    bk_users *used[VIEW_USES_COUNT];
} api_view;

/// What the source of a frame reads, which lives as long as it does.
typedef struct api_frame_parts {
    bk_layers layers;
    bk_bracket_looks looks;
    bk_row_order_rules order;
} api_frame_parts;

/// What is painted, without the selections.
bk_frame_source bk_api_frame_source(api_view *self, api_frame_parts *parts);

/// A frame as the app sees it.
blk_frame bk_api_frame_of(const api_view *self, const bk_frame *made);

api_view *bk_api_view(blk_view *view);
const api_view *bk_api_view_const(const blk_view *view);

/// Follows the text, shows what a command or an undo left to see, and measures the rows on the
/// screen. What asks about a view does it first, and then it answers as after a frame. False if
/// some width is missing: then nothing moved.
bool bk_api_view_settle(api_view *self);

/// The selections of the editor, with the side of each cursor. Gives how many.
uint32_t bk_api_view_selections(api_view *self);

/// Everything that marks its text.
bk_layers bk_api_view_layers(api_view *self);

/// The layers of the brackets that are shown, up to `API_BRACKET_LAYERS_MAX`. How many.
uint32_t bk_api_view_bracket_layers(api_view *self, bk_layer *layers);

/// If the brackets changed after those layers were made, as when the rows of a frame give colours
/// to more lines. Then the next frame may show another pair.
bool bk_api_view_pairs_are_old(const api_view *self);

/// Around everything that a call paints, so that it does not wait for the colours of thousands of
/// lines that a command changed: `bk_bracket_pairs_show`. If it answers true, the brackets may not
/// be the right ones yet, and the next frames go on. Takes from `*lines` the ones that it colours.
bool bk_api_view_pairs_show(const api_view *self, uint32_t *lines);
void bk_api_view_pairs_shown(const api_view *self);

/// The looks of the brackets. False if they have none.
bool bk_api_view_bracket_looks(const api_view *self, bk_bracket_looks *looks);

/// Orders the rows of now, for one question, and what it knew before is forgotten. NULL if the view
/// has no memory for it, and then every row goes to the right.
bk_row_order *bk_api_view_order(api_view *self);
bk_row_order_rules bk_api_view_order_rules(const api_view *self);

bk_row_room bk_api_view_room(api_view *self);

// A view, as its parts of the API share it. `docs/budgets/view.md` has its memory.
#pragma once

#define BLK_UNSTABLE
#include "blinky.h"

#include "edit/cursor.h"
#include "edit/editor.h"
#include "edit/reveals.h"
#include "view/cursor_rows.h"
#include "view/decorations.h"
#include "view/frame.h"
#include "view/layers.h"
#include "view/projection.h"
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
    const blk_finding *finding; // Or NULL.
    blk_view_settings settings; // Without its texts.
    bk_wrap_found wrap;
    api_wanted wanted;
    bk_selection *selections; // One for each cursor.
    uint32_t *asides;         // The same.
    uint8_t *row_text;        // The letters of one row.
    uint32_t cursors_max;
    uint32_t row_bytes_max;
    uint32_t page_size;
} api_view;

api_view *bk_api_view(blk_view *view);
const api_view *bk_api_view_const(const blk_view *view);

/// Follows the text, and shows what a command or an undo left to see. False if some width is
/// missing: then nothing moved.
bool bk_api_view_settle(api_view *self);

/// The selections of the editor, with the side of each cursor. Gives how many.
uint32_t bk_api_view_selections(api_view *self);

/// Everything that marks its text.
bk_layers bk_api_view_layers(const api_view *self);

bk_row_room bk_api_view_room(const api_view *self);

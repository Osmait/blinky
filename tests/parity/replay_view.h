// The view of an editor of `cursor_replay.c`: its rows, the lines that are hidden, and the screen
// that a test says there is.
#pragma once

#include "edit/editor.h"
#include "text/document.h"
#include "view/cursor_rows.h"
#include "view/line_walk.h"
#include "view/projection.h"

#include <stdbool.h>
#include <stdint.h>

#define REPLAY_VIEW_BYTES (1U << 20U)

typedef struct replay_view {
    bk_cursor_rows rows; // First: what the rows get as their context is also the view.
    bk_projection projection;
    bk_line_rules rules;
    uint32_t screen_first;
    uint32_t screen_last;
    bool is_open;
} replay_view;

/// Lines do not wrap until `replay_view_wrap`. `memory` has `REPLAY_VIEW_BYTES` and its alignment.
void replay_view_open(replay_view *view, bk_document *document, uint32_t tab_size, uint8_t *memory);
/// Before its document ends. Nothing happens if it is closed.
void replay_view_close(replay_view *view);

/// The editor goes by its rows, which have the tab of the editor.
void replay_view_follow(replay_view *view, bk_editor *editor);

/// `wordWrapColumn`, or zero not to wrap.
void replay_view_wrap(replay_view *view, uint32_t columns, bk_wrapping_indent indent);

/// `setHiddenAreas`: `lines` has the first and the last line of each area, from one.
void replay_view_hide(replay_view *view, const uint32_t *lines, uint32_t areas_count);

// An app with a view, for the tests of its API. Each letter is 8 units wide and a pixel has 4, so
// a column is 2 pixels. A row has 10.
#pragma once

#define BLK_UNSTABLE
#include "blinky.h"

#include "text/app.h"

#include <stdint.h>

#define WORLD_CURSORS_MAX 8U
#define WORLD_ROW UINT64_C(10)
#define WORLD_COLUMN UINT64_C(2)

typedef struct view_world {
    app_memory memory;
    blk_document *document;
    blk_editor *editor;
    blk_view *view;
    blk_view_settings settings; // Of the last options that were asked for.
} view_world;

/// 20 columns and 5 rows, without wrapping.
blk_view_settings view_world_settings(void);
/// With the settings above, which are in the world: a test may change them before it makes a view.
blk_view_options view_world_options(view_world *self);

/// NULL for the settings above.
void view_world_open(view_world *self, const char *text, const blk_view_settings *settings);
void view_world_close(view_world *self);

/// The next frame, or the end of the test.
blk_frame view_world_frame(view_world *self);
blk_view_info view_world_info(view_world *self);

/// The letters of a row of a frame are these, or the end of the test.
void view_world_row_is(const blk_frame *frame, uint32_t row, const char *expected);

blk_result view_world_run(view_world *self, uint32_t kind, const char *text);
/// One cursor there.
void view_world_cursor(view_world *self, uint64_t place);
/// So many lines with their number in 3 digits, and nothing after the last one.
const char *view_world_lines(uint32_t count);

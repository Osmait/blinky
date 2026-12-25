// An edit over a view, for the tests of what is painted. The letters have 8 pixels, the rows have
// 10, and the first row is at 5.
#pragma once

#include "features/edit_boxes.h"
#include "features/edit_lines.h"
#include "features/edit_look.h"
#include "features/edit_measure.h"
#include "features/edit_piece.h"
#include "text/app.h"
#include "text/document.h"
#include "text/reader.h"
#include "view/projection.h"

#include <stdint.h>

typedef struct scene {
    app_memory app;
    bk_document *document;
    bk_reader reader;
    bk_projection projection;
    bk_edit_piece pieces[2];
    bk_edit_lines lines;
    bk_edit_boxes boxes;
    bk_edit_measure measure;
    bk_edit_screen screen;
    bk_edit_look_question edit;
    bk_edit_boxes_question question;
} scene;

/// The only one.
extern scene stage;

bk_edit_piece scene_piece(uint32_t start, uint32_t end, const char *text);

/// `columns` is where rows wrap, or zero. Up to two pieces.
void scene_open(const char *text, uint32_t columns, const bk_edit_piece *pieces, uint32_t count);

/// The boxes of the edit, which has to be shown in this way.
void scene_make(bk_edit_look look);
void scene_close(void);

/// Ends the test if one of the boxes is another one.
void scene_box_is(uint32_t index, bk_edit_box_kind kind, uint32_t left, uint32_t top,
    uint32_t width, uint32_t height);

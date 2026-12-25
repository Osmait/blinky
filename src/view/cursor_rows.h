// The rows of a projection as the commands of an editor ask for them (`edit/rows.h`).
#pragma once

#include "edit/rows.h"
#include "view/projection.h"
#include "view/row_order.h"
#include "view/scroll.h"

/// It owns nothing, and its address cannot change while an editor uses its rows.
typedef struct bk_cursor_rows {
    bk_projection *projection; // With a document.
    bk_scroll *scroll;         // What is on the screen. NULL if everything is.
    bk_row_order
        *order; // Started with this projection, or NULL if no line goes from right to left.
    bk_rows rows;
} bk_cursor_rows;

void bk_cursor_rows_open(bk_cursor_rows *own, bk_projection *projection, bk_scroll *scroll);

#include "view/cursor_rows.h"

#include "base/assert.h"
#include "base/units.h"
#include "edit/cursor.h"
#include "edit/rows.h"
#include "edit/spots.h"
#include "text/blocks.h"
#include "text/document.h"
#include "text/positions.h"
#include "text/reader.h"
#include "view/projection.h"
#include "view/row_order.h"
#include "view/row_text.h"
#include "view/scroll.h"

#include <stdbool.h>
#include <stddef.h>
#include <stdint.h>

static bk_projection *rows_projection(void *context) {
    const bk_cursor_rows *own = context;
    BK_ASSERT(own->projection != NULL);
    BK_ASSERT(own->projection->document != NULL);
    return own->projection;
}

// Past the last row, the last one. Looking at a line for the first time may leave another row with
// this number, so it looks until nothing more is measured: whoever asks twice gets the same row.
static bk_view_row rows_find(bk_projection *projection, uint32_t row) {
    BK_ASSERT(row < UINT32_MAX);
    bk_view_row found = {.row = 0};
    bk_settling settling = {.turns = 0};
    while (bk_projection_is_moving(projection, &settling)) {
        const uint32_t last = bk_projection_rows(projection) - 1U;
        found = bk_projection_row(projection, row < last ? row : last);
        BK_ASSERT(projection->line.line == found.line);
    }
    return found;
}

static uint32_t rows_count(void *context) {
    const uint32_t rows = bk_projection_rows(rows_projection(context));
    BK_ASSERT(rows > 0);
    BK_ASSERT(rows < UINT32_MAX);
    return rows;
}

static bk_row rows_row(void *context, uint32_t row) {
    bk_projection *projection = rows_projection(context);
    const bk_view_row found = rows_find(projection, row);
    const uint32_t narrow = projection->rules.widths.narrow;
    BK_ASSERT(narrow > 0);
    // Never wider than a part of the row.
    BK_ASSERT(found.start_width <= UINT32_MAX);
    const uint32_t blanks = (uint32_t)found.start_width / narrow;
    return (bk_row){.line = found.line,
        .bytes = found.bytes,
        .blanks = blanks,
        .is_first = found.row_in_line == 0};
}

static bk_chunk rows_chunk(void *context, uint32_t row, uint32_t at, bool is_after) {
    bk_projection *projection = rows_projection(context);
    const bk_view_row found = rows_find(projection, row);
    BK_ASSERT(found.row <= row);
    BK_ASSERT(at <= found.bytes);
    return bk_row_text_chunk(projection, &found, at, is_after);
}

static bk_view_place rows_place(bk_projection *projection, bk_spot spot) {
    const uint32_t rows = bk_projection_rows(projection);
    BK_ASSERT(rows > 0);
    BK_ASSERT(spot.line.at < UINT32_MAX);
    if (spot.line.at < rows) return (bk_view_place){.row = spot.line.at, .at = spot.column};
    return (bk_view_place){.row = rows - 1U, .at = UINT32_MAX};
}

static bk_spot rows_spot(bk_view_place place) {
    BK_ASSERT(place.row < UINT32_MAX);
    const bk_spot spot = {.line = {place.row}, .column = place.at};
    BK_ASSERT(spot.column == place.at);
    return spot;
}

static bk_spot rows_stop(void *context, bk_spot spot, bk_affinity affinity) {
    bk_projection *projection = rows_projection(context);
    BK_ASSERT(affinity <= BK_AFFINITY_RIGHT_OF_HINT);
    BK_ASSERT(spot.line.at < UINT32_MAX);
    return rows_spot(bk_projection_stop(projection, rows_place(projection, spot), affinity));
}

static bk_spot rows_of_text(void *context, bk_spot spot, uint32_t aside) {
    bk_projection *projection = rows_projection(context);
    const bk_reader reader = bk_document_reader(projection->document);
    BK_ASSERT(spot.line.at < bk_line_count(&reader));
    const uint32_t start = bk_line_start(&reader, spot.line).of[BK_SUM_BYTES];
    const bk_byte place = {start + spot.column};
    BK_ASSERT(bk_reader_is_place(&reader, place.at));
    return rows_spot(bk_projection_place_aside(projection, place, aside));
}

static bk_spot rows_to_text(void *context, bk_spot spot, uint32_t *aside) {
    bk_projection *projection = rows_projection(context);
    bk_view_place place = rows_place(projection, spot);
    place.row = rows_find(projection, place.row).row;
    bk_byte byte = bk_projection_text_at(projection, place);
    *aside = bk_projection_aside(projection, place);
    const bk_reader reader = bk_document_reader(projection->document);
    // The column may be of the row that had this number before something was measured, and inside
    // of a letter of this one. Then the command runs again, and the place is of no use.
    while (!bk_reader_is_place(&reader, byte.at)) byte.at -= 1;
    const bk_spot found = bk_spot_at(&reader, byte.at);
    BK_ASSERT(found.line.at == projection->line.line);
    BK_ASSERT(found.column <= byte.at);
    return found;
}

static uint32_t rows_line_seen(void *context, uint32_t line, bool is_up) {
    const bk_projection *projection = rows_projection(context);
    const uint32_t found = bk_projection_line_seen(projection, line, is_up);
    BK_ASSERT(found == UINT32_MAX || (is_up ? found <= line : found >= line));
    BK_ASSERT(found == UINT32_MAX || bk_projection_is_seen(projection, (bk_line){found}));
    return found;
}

static bk_rows_screen rows_screen(void *context) {
    const bk_cursor_rows *own = context;
    const uint32_t rows = bk_projection_rows(rows_projection(context));
    BK_ASSERT(rows > 0);
    if (own->scroll == NULL) return (bk_rows_screen){.first = 0, .last = rows - 1U};
    const bk_scroll_window window = bk_scroll_window_get(own->scroll);
    BK_ASSERT(window.first_whole <= window.last_whole);
    BK_ASSERT(window.last_whole < bk_projection_rows(own->projection));
    return (bk_rows_screen){.first = window.first_whole, .last = window.last_whole};
}

static void rows_measure(void *context, uint32_t line, uint32_t around) {
    bk_projection *projection = rows_projection(context);
    BK_ASSERT(around > 0);
    BK_ASSERT(line < UINT32_MAX);
    bk_projection_measure(projection, (bk_line){line}, around);
}

static uint64_t rows_version(void *context) {
    const bk_projection *projection = rows_projection(context);
    BK_ASSERT(projection->version < UINT64_MAX / 2U);
    BK_ASSERT(projection->hides < UINT64_MAX / 2U);
    return projection->version + projection->hides;
}

static uint64_t rows_measures(void *context) {
    const bk_projection *projection = rows_projection(context);
    BK_ASSERT(projection->measures < UINT64_MAX);
    return projection->measures;
}

static bool rows_is_from_right(void *context, uint32_t row) {
    const bk_cursor_rows *own = context;
    if (own->order == NULL) return false;
    const bk_view_row found = rows_find(rows_projection(context), row);
    BK_ASSERT(own->order->projection == own->projection);
    BK_ASSERT(own->projection->line.line == found.line);
    return bk_row_order_line_is_from_right(own->order);
}

static bool rows_is_rough(void *context) {
    const bk_projection *projection = rows_projection(context);
    BK_ASSERT(projection->rules.letter_widths != NULL || projection->rough_lines == 0);
    BK_ASSERT(projection->rough_lines <= UINT32_MAX - projection->rough_line);
    return bk_projection_is_rough(projection);
}

void bk_cursor_rows_open(bk_cursor_rows *own, bk_projection *projection, bk_scroll *scroll) {
    BK_ASSERT(projection->document != NULL);
    BK_ASSERT(scroll == NULL || scroll->projection == projection);
    *own = (bk_cursor_rows){.projection = projection, .scroll = scroll};
    own->rows = (bk_rows){
        .context = own,
        .text = {.context = own, .chunk = rows_chunk},
        .count = rows_count,
        .row = rows_row,
        .stop = rows_stop,
        .of_text = rows_of_text,
        .to_text = rows_to_text,
        .line_seen = rows_line_seen,
        .screen = rows_screen,
        .measure = rows_measure,
        .measures = rows_measures,
        .version = rows_version,
        .is_from_right = rows_is_from_right,
        .is_rough = rows_is_rough,
    };
}

// Which part of a view is on the screen: the `ViewLayout` of Monaco. What stays there is a place of
// the text and some pixels from its row, never a height, so nothing moves when the lines above are
// measured, wrapped in another way or changed.
#pragma once

#include "base/arena.h"
#include "base/result.h"
#include "text/marks.h"
#include "view/projection.h"

#include <stdbool.h>
#include <stdint.h>

/// All in pixels, up to `BK_HEIGHT_MAX`, but for the rows.
typedef struct bk_scroll_options {
    uint32_t width;
    uint32_t height;
    uint32_t space_top; // Before the first row and after the last one.
    uint32_t space_bottom;
    uint32_t bar_width;    // Of the vertical bar, if it covers the text.
    uint32_t bar_height;   // Of the horizontal bar, which is there if something is wider.
    uint32_t space_right;  // After the widest row.
    uint32_t rows_around;  // That are seen above and below a cursor.
    bool is_around_always; // Also after a click.
    bool is_past_end;      // Until only the last row is seen.
    bool is_cut_at_width;  // Rows wrap at the width of the view, so there is nothing after them.
} bk_scroll_options;

typedef struct bk_scroll {
    bk_projection *projection;
    bk_scroll_options options;
    bk_marks marks; // Only `mark`: what stays at the top.
    bk_mark mark;
    int64_t from_row; // From the top of its row to the top of the screen. It may be past the end.
    uint64_t left;    // As it was asked, which may be past the end.
    uint32_t widest;  // Of the rows that somebody painted.
    bool is_at_start; // Before everything, whatever comes there later.
    // When the rows on the screen were measured: the changes of the spans, and the height of
    // everything, which is zero if the screen moved since then.
    uint64_t seen_changes;
    uint64_t seen_height;
} bk_scroll;

/// The rows on the screen.
typedef struct bk_scroll_window {
    uint64_t top;
    uint32_t first;
    uint32_t last;
    uint32_t first_whole; // The same, but for the ones that are cut.
    uint32_t last_whole;
    uint32_t center;
} bk_scroll_window;

/// Where something is left. The ones that say `OUTSIDE` do nothing if it is already seen.
typedef enum bk_scroll_kind {
    BK_SCROLL_NEAREST = 0,
    BK_SCROLL_CENTER,
    BK_SCROLL_CENTER_OUTSIDE,
    BK_SCROLL_TOP,
    BK_SCROLL_BOTTOM,
    BK_SCROLL_NEAR_TOP,
    BK_SCROLL_NEAR_TOP_OUTSIDE,
} bk_scroll_kind;

typedef struct bk_scroll_target {
    bk_mark_range range; // Of the text.
    bk_scroll_kind kind;
    bool is_cursors; // From the first cursor to the last one. If they do not fit, nothing moves.
    bool is_minimal; // Without rows around it.
    bool is_mouse;   // The person is looking at it already.
    uint32_t aside;  // Of an empty range: on which side of a cut it is, as `bk_projection_aside`.
} bk_scroll_target;

/// Pixels from the start of a row.
typedef struct bk_scroll_columns {
    uint32_t start;
    uint32_t end;
    uint32_t space_left;  // `HORIZONTAL_EXTRA_PX`, which is 30.
    uint32_t space_right; // `revealHorizontalRightPadding`.
    bool is_cursors;
    bool is_minimal;
} bk_scroll_columns;

bk_scroll bk_scroll_create(bk_arena *arena);

/// From now on it says what is seen of a projection that has a document, until
/// `bk_scroll_detach`. The projection tells it the changes.
void bk_scroll_attach(
    bk_scroll *scroll, bk_projection *projection, const bk_scroll_options *options);
void bk_scroll_detach(bk_scroll *scroll);

void bk_scroll_options_set(bk_scroll *scroll, const bk_scroll_options *options);
/// The widest row that was painted.
void bk_scroll_widest_set(bk_scroll *scroll, uint32_t widest);

/// The size of everything, which is never less than what is seen.
uint64_t bk_scroll_height(const bk_scroll *scroll);
uint32_t bk_scroll_width(const bk_scroll *scroll);

/// Where the screen starts. Past the end is the end, but what was asked is kept: if more text
/// comes, the screen goes after it for that long.
uint64_t bk_scroll_top(bk_scroll *scroll);
void bk_scroll_top_set(bk_scroll *scroll, uint64_t top);
uint32_t bk_scroll_left(const bk_scroll *scroll);
void bk_scroll_left_set(bk_scroll *scroll, uint64_t left);

/// What stays on the screen, to go back to it if something could not be shown after all. The text
/// is the same meanwhile.
typedef struct bk_scroll_state {
    uint32_t place;
    int64_t from_row;
    uint64_t left;
    uint32_t widest;
    bool is_at_start;
} bk_scroll_state;

bk_scroll_state bk_scroll_state_get(const bk_scroll *scroll);
void bk_scroll_state_set(bk_scroll *scroll, const bk_scroll_state *state);

/// The rows on the screen, all of them measured.
bk_scroll_window bk_scroll_window_get(bk_scroll *scroll);
/// Only measures them, if something changed since they were. For who answers about one place: then
/// it says the same as after a frame, and what is on the screen is never a guess.
void bk_scroll_measure(bk_scroll *scroll);

/// Moves the screen until a part of the text is seen.
void bk_scroll_reveal(bk_scroll *scroll, const bk_scroll_target *target);
void bk_scroll_reveal_columns(bk_scroll *scroll, const bk_scroll_columns *columns);

// Where the letters of a row are on the screen when some go from right to left. A row that has them
// has runs: letters that are together in the text and on the screen, and go to one side. How wide
// each letter is, and how far it is in the text, is `view/row_text.h`, and it is the same with
// runs. `docs/budgets/bidi.md` says what it takes.
//
// Most rows have none. `bk_row_order_open` answers false for them, and then the widths of the text
// are the places of the screen.
#pragma once

#include "blinky.h"

#include "base/arena.h"
#include "base/bidi.h"
#include "edit/colours.h"
#include "language/given_tokens.h"
#include "view/decorations.h"
#include "view/projection.h"
#include "view/row_text.h"

#include <stdbool.h>
#include <stdint.h>

/// Where a line starts, if no decoration says it.
typedef enum bk_row_direction {
    BK_ROW_FROM_LEFT,
    BK_ROW_FROM_RIGHT,
    BK_ROW_BY_TEXT, // Its first strong letter says it.
} bk_row_direction;

/// What the order of a line depends on, besides its text and its hints.
typedef struct bk_row_order_rules {
    const bk_decorations *decorations; // Or NULL.
    bk_decorations_filter filter;
    bk_colours *colours; // Each token with a letter from right to left is apart. Or NULL.
    const bk_given *given[BK_GIVEN_LAYERS];
    bk_row_direction direction;
    uint32_t row_bytes_max; // What is after them in a row is not there.
    uint64_t width;         // Of the screen: a row from right to left ends at its right side.
    bool is_control_shown;
} bk_row_order_rules;

typedef struct bk_row_order_run {
    uint32_t start;  // In the row. It ends where the next one starts.
    uint32_t seen;   // The number of the run that is in this place of the screen, from the left.
    uint64_t before; // How far its start is in the text.
    uint64_t left;   // On the screen.
} bk_row_order_run;

/// The versions of what a line was ordered with.
typedef struct bk_row_order_versions {
    const bk_document *document;
    uint64_t text;
    uint64_t hints; // And its widths.
    uint64_t rows;
    uint64_t decorations;
    uint64_t given[BK_GIVEN_LAYERS];
    uint64_t colours;
} bk_row_order_versions;

/// What the decorations and the text of the last line that was asked say of its direction. It is
/// the same for all its rows and for all its cursors.
typedef struct bk_row_order_side {
    uint32_t line; // `UINT32_MAX` for none.
    uint64_t text; // The versions that it was asked with.
    uint64_t decorations;
    int32_t asked;
    bool has_text; // `is_from_right` is known too.
    bool is_from_right;
} bk_row_order_side;

typedef struct bk_row_order {
    bk_row_order_rules rules;
    bk_row_order_versions versions;
    const bk_projection *projection;
    bk_row_order_side side;
    bk_bidi bidi;
    uint8_t *text; // Of the line with its hints, or of a row if the line is too long.
    bk_row_order_run *runs;
    uint32_t bytes_max; // Zero if there is no memory, and then nothing is ordered.
    // The line at hand.
    uint32_t line;
    uint32_t text_start; // In the line with its hints.
    uint32_t text_bytes;
    uint32_t base;  // One if the line goes from right to left.
    bool is_whole;  // All of it is in `text`.
    bool is_plain;  // Nothing in it changes the order.
    bool has_state; // The colours knew the line, and this is the state before it.
    uint32_t state;
    // The row at hand.
    bk_view_row row;
    uint32_t bytes;
    uint32_t runs_count;
    uint64_t end;  // How far the row ends in the text.
    uint64_t left; // Where its letters are on the screen.
    uint64_t right;
    bk_row_near near; // For who asks about it in several calls. It starts at zero with each row.
    bool has_row;
    bool is_rough; // Some width of it was missing, so it is looked at again.
    bool is_ordered;
    bool was_there; // The last question found it as it was, and measured nothing.
    bool is_text;   // It is no row, but some letters that are not in the document.
} bk_row_order;

/// Over an arena that measures it only counts. Zero bytes take nothing.
bk_row_order bk_row_order_create(bk_arena *arena, uint32_t bytes_max);

/// Whoever asks about rows calls it before, and until then nothing that they depend on may change.
/// The line at hand stays if nothing of it did since the last time, and so does the row if the
/// screen is as wide: an app asks for the box of each decoration of a row, one by one.
/// `row_bytes_max` is not more than the bytes it was created with.
void bk_row_order_start(
    bk_row_order *own, const bk_projection *projection, const bk_row_order_rules *rules);

/// Before something that it knows by its address may be another one there.
void bk_row_order_forget(bk_row_order *own);

/// What the decorations of the line at hand say of its direction: less than zero, zero, or more.
int32_t bk_row_order_asked(bk_row_order *own);

/// Whether the line at hand goes from right to left. It forgets the row that it knew.
bool bk_row_order_line_is_from_right(bk_row_order *own);

/// Whether a row goes to the right for sure, for who has its text at hand: all of it, with its
/// hints. It is much faster than `bk_row_order_open`, which would say the same. It may be false for
/// one that does go to the right.
bool bk_row_order_is_plain(const bk_row_order *own, const bk_view_row *row, const uint8_t *text);

/// Finds the runs of a row, whose line the projection has at hand. False if it has none, and then
/// nothing else can be asked. `is_rough` is set if some width is missing.
bool bk_row_order_open(bk_row_order *own, const bk_view_row *row, bool *is_rough);

/// Letters that are not in the document, as a line of one row.
typedef struct bk_row_order_text {
    const uint8_t *text;
    uint32_t bytes; // Not more than `bytes_max`. All of them are whole letters.
    uint32_t skip;  // The first ones are before the row, and this is how wide they are.
    uint64_t skip_width;
    const blk_next_edit_colour *colours; // Its tokens. They end from `origin` on.
    uint32_t colours_count;
    uint32_t origin;
    bool is_from_right;
} bk_row_order_text;

/// Whether a line with that text, which no decoration is about, goes from right to left.
bool bk_row_order_text_is_from_right(const bk_row_order *own, const uint8_t *text, uint32_t bytes);

/// Finds the runs of some letters, and then all that is asked about a row may be asked about them,
/// but what is at a place of the screen and `bk_row_order_letters`. They start at zero. The row at
/// hand is no more. `is_rough` as in `bk_row_order_open`.
void bk_row_order_open_text(bk_row_order *own, const bk_row_order_text *text, bool *is_rough);

/// Whether the line of the row goes from right to left.
bool bk_row_order_is_from_right(const bk_row_order *own);

/// Where the cursor is painted at a byte of the row. Where two runs meet there are two places, and
/// it is the one most at the left, as in Monaco. A place where a token starts only looks at it.
uint64_t bk_row_order_x(const bk_row_order *own, uint32_t at, bool *is_rough);

/// The same, and it only measures from the last question of the same row, as `bk_row_width_near`.
uint64_t bk_row_order_x_near(
    const bk_row_order *own, uint32_t at, bk_row_near *near, bool *is_rough);

/// The room that the hints without letters have at a place, which goes with the letter after it, or
/// with the last one. Without them it has no width, and it is where one would open.
typedef struct bk_row_order_gap {
    uint64_t left;
    uint64_t right;
    bool is_from_right; // As the letter that it goes with.
} bk_row_order_gap;

bk_row_order_gap bk_row_order_gap_at(const bk_row_order *own, uint32_t at, bool *is_rough);

/// Whether the letter at a byte of the row goes from right to left. At its end, the last one.
bool bk_row_order_letter_is_from_right(const bk_row_order *own, uint32_t at);

/// What is at a place of the screen.
typedef struct bk_row_order_hit {
    uint32_t at;    // The place between two letters that is closest.
    uint64_t width; // How far it is in the text, as if all of it went to the right.
    bool is_past;   // After the last letter.
} bk_row_order_hit;

bk_row_order_hit bk_row_order_at(const bk_row_order *own, uint64_t x, bool *is_rough);

typedef struct bk_row_order_box {
    uint64_t left;
    uint64_t right;
} bk_row_order_box;

/// Goes over the boxes of some letters of the row, from the left. Two that touch are one.
typedef struct bk_row_order_boxes {
    uint64_t start; // How far they are in the text.
    uint64_t end;
    uint32_t first; // Of the runs that have them.
    uint32_t last;
    uint32_t seen; // The next place of the screen, of the ones where those runs are.
    uint32_t seen_end;
} bk_row_order_boxes;

bk_row_order_boxes bk_row_order_boxes_of(
    const bk_row_order *own, uint32_t start, uint32_t end, bool *is_rough);

/// The same, and it only measures from where the last question of the same row started.
bk_row_order_boxes bk_row_order_boxes_near(
    const bk_row_order *own, bk_row_range range, bk_row_near *near, bool *is_rough);
bool bk_row_order_boxes_next(
    const bk_row_order *own, bk_row_order_boxes *walk, bk_row_order_box *box);

/// From the first box of some letters to the last one. With no letters, the place of the cursor.
bk_row_order_box bk_row_order_around(
    const bk_row_order *own, uint32_t start, uint32_t end, bool *is_rough);

/// One of the runs, from the left.
typedef struct bk_row_order_seen {
    bk_row_range range;
    uint64_t left;
    uint64_t right;
    uint32_t level; // Of UAX #9: it goes from right to left if it is odd.
} bk_row_order_seen;

bk_row_order_seen bk_row_order_run_seen(const bk_row_order *own, uint32_t index);

/// Letters of `bk_row_letters_copy` with all that the row has, from how far they are in the text to
/// where they are on the screen.
void bk_row_order_letters(const bk_row_order *own, bk_row_letter *letters, uint32_t count);

/// A number that is another one if the runs are others. It is never zero.
uint64_t bk_row_order_number(const bk_row_order *own);

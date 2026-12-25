// Where the small window goes that shows an edit out of the screen: at the right of some lines
// close to the cursor, over nothing if there is room for it. As `longDistanceHint` of Monaco, with
// the same numbers. Everything is in pixels.
#pragma once

#include <stdbool.h>
#include <stdint.h>

/// The lines before the one of the hint, and after it, that are looked at.
#define BK_FAR_LINES_AROUND 5U
#define BK_FAR_LINES_MAX (1U + (2U * BK_FAR_LINES_AROUND))

/// Around the letters: a margin, a space and a border.
#define BK_FAR_MARGIN 5U
/// Under them, for what the window says.
#define BK_FAR_BAR_HEIGHT 20U
/// More than the rows, so that they do not scroll.
#define BK_FAR_EXTRA_HEIGHT 2U

/// A line that is seen.
typedef struct bk_far_line {
    uint64_t top;
    uint32_t line;
    uint32_t height;
    uint32_t width; // Of its widest row.
} bk_far_line;

typedef struct bk_far_question {
    const bk_far_line *lines; // In order, one at least. The line of the hint is one of them.
    uint32_t count;
    uint32_t line;           // The one of the hint.
    uint32_t width;          // Of the text, without its bar.
    uint32_t width_all;      // With it.
    uint32_t preview_width;  // Of the letters that it shows.
    uint32_t preview_height; // Of their rows.
} bk_far_question;

typedef struct bk_far_place {
    uint64_t top;
    uint32_t left;
    uint32_t width; // Of all the window.
    uint32_t height;
    bool is_over; // There was no room, and it goes over the text.
} bk_far_place;

/// False if not even a small one fits.
bool bk_far_place_of(const bk_far_question *question, bk_far_place *place);

/// `scrollToReveal`: how far to the right a window has to be to show a range. It moves as little as
/// it can, and of a range that does not fit it shows the start.
uint32_t bk_far_reveal(uint32_t scrolled, uint32_t width, uint32_t start, uint32_t end);

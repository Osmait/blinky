// At which column the lines of a view wrap, from the options of Monaco: `wordWrap`, its two
// overrides and `wordWrapColumn`. It is `EditorLayoutInfoComputer` without what only the app knows.
#pragma once

#include <stdbool.h>
#include <stdint.h>

/// `wordWrap`.
typedef enum bk_wrap {
    BK_WRAP_OFF = 0,
    BK_WRAP_ON,      // At the width of the view.
    BK_WRAP_COLUMN,  // `wordWrapColumn`: at a column.
    BK_WRAP_BOUNDED, // At the first of the two.
    BK_WRAP_INHERIT, // Only of an override: as the one before it.
} bk_wrap;

typedef struct bk_wrap_options {
    bk_wrap wrap;
    bk_wrap override_first; // `wordWrapOverride1`.
    bk_wrap override_last;  // `wordWrapOverride2`, which goes over the other one.
    uint32_t column;        // `wordWrapColumn`. Zero counts as one.
    uint32_t width;         // Pixels of the text of the view: `contentWidth`.
    uint32_t bar_width;     // Pixels of the vertical bar over them.
    uint32_t narrow;        // Units of a narrow letter.
    uint32_t units;         // In a pixel.
    bool has_indicator;     // `wordWrapIndicator`: the last column is for it.
    // The text is almost all long lines and somebody listens to it, so it wraps unless an override
    // says something: `isWordWrapMinified`.
    bool is_for_long_lines;
} bk_wrap_options;

typedef struct bk_wrap_found {
    uint32_t columns_seen; // `viewportColumn`: how many fit in the view.
    uint32_t column;       // Zero if lines never wrap.
    bool is_at_width;      // `isViewportWrapping`.
    bool is_for_long_lines;
} bk_wrap_found;

bk_wrap_found bk_wrap_find(const bk_wrap_options *options);

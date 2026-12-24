// What makes a line higher than its rows: zones between two rows, which the app fills with what it
// wants, and rows with a height of their own. The view zones and the `lineHeight` of a decoration
// of Monaco. Both follow the text, because they are marks.
#pragma once

#include "base/arena.h"
#include "base/result.h"
#include "text/marks.h"
#include "view/line_rows.h"

#include <stdbool.h>
#include <stdint.h>

/// Of a zone or a row, in pixels. All of them together have to fit in 31 bits.
#define BK_HEIGHT_MAX 65535U
#define BK_ZONES_MAX 32768U
/// A height in rows is in parts of this: one row and a half is `BK_ROW_PARTS * 3 / 2`.
#define BK_ROW_PARTS 65536U
#define BK_ROW_PARTS_MAX (256U * BK_ROW_PARTS)

typedef struct bk_zone_options {
    uint32_t place; // It goes after the row that has this byte of the text.
    uint32_t value; // Of the app.
    uint32_t height;
    uint32_t min_width; // Pixels, so that all of it can be seen by moving to the right.
    int32_t ordinal;    // After one row, the smaller ones go first. Or else, the ones added before.
    uint8_t affinity;   // `bk_affinity`: which row, if one ends at the place.
    bool is_in_rows;    // The height is in parts of a row, and not in pixels.
    bool is_first;      // Before the first row, and `place` says nothing.
    bool is_in_hidden;  // It is seen where lines are hidden too.
} bk_zone_options;

typedef struct bk_zone_entry {
    uint64_t turn; // Which one came first.
    uint32_t height;
    uint32_t min_width;
    int32_t ordinal;
    uint8_t affinity;
    bool is_in_rows;
    bool is_first;
    bool is_in_hidden;
} bk_zone_entry;

/// A zone of a line. The row is of the line, and the zone goes after it.
typedef struct bk_line_zone {
    uint32_t index;
    uint32_t row;
    uint32_t height;
} bk_line_zone;

/// Some rows of a line that have one height.
typedef struct bk_tall_rows {
    uint32_t first;
    uint32_t last;
    uint32_t height;
} bk_tall_rows;

typedef struct bk_tall_sum {
    uint32_t rows;
    uint64_t height;
} bk_tall_sum;

/// What was so when a line was loaded. While all of it is, there is no need to load it again.
typedef struct bk_heights_loaded {
    bool is_valid;
    bool has_tall;
    uint32_t line;
    uint32_t row_height;
    uint64_t document; // Its version.
    uint64_t rules;    // The ones of the projection.
    uint64_t hides;
    uint64_t seen;
} bk_heights_loaded;

typedef struct bk_heights {
    bk_marks zones;
    bk_marks tall; // Their value is the height, in parts of a row.
    bk_zone_entry *entries;
    bk_heights_loaded loaded;
    // Of the line that somebody looks at.
    bk_line_zone *line_zones;
    bk_tall_rows *line_tall; // As they are asked, and may be one over another.
    bk_tall_rows *line_parts;
    uint32_t *line_heap;
    uint32_t zones_count;
    uint32_t tall_count;
    uint32_t parts_count;
    uint32_t first_height; // Of the zones before the first row.
    uint32_t first_count;  // The zones before the first row.
    uint32_t zones_width;  // The `min_width` of the widest one.
    uint32_t zones_widest; // How many are so wide. Zero if none has a width.
    uint64_t turns;
} bk_heights;

bk_heights bk_heights_create(bk_arena *arena, uint32_t zones_max, uint32_t tall_max);
void bk_heights_clear(bk_heights *heights);

/// `BK_LIMIT_REACHED` if there is no room, and `BK_INVALID` if it is too high.
bk_result bk_heights_zone_add(bk_heights *heights, const bk_zone_options *options, bk_mark *added);
void bk_heights_zone_remove(bk_heights *heights, bk_mark zone);

/// The rows of a range are so high, in parts of a row. If a row has several, the highest one.
bk_result bk_heights_tall_add(
    bk_heights *heights, bk_mark_range range, uint32_t parts, bk_mark *added);

/// The height of something in rows, rounded to a pixel.
uint32_t bk_heights_of_parts(uint32_t parts, uint32_t row_height);
uint32_t bk_heights_of_zone(const bk_heights *heights, uint32_t index, uint32_t row_height);

/// Starts with another line, which has nothing. Then come its zones and its tall rows in any order.
void bk_heights_line_start(bk_heights *heights);
void bk_heights_line_zone(bk_heights *heights, const bk_line_zone *zone);
void bk_heights_line_tall(bk_heights *heights, const bk_tall_rows *rows);
/// Leaves the zones in the order that they are seen, and in `line_parts` the tall rows in parts
/// that are not one over another.
void bk_heights_line_end(bk_heights *heights);

/// How many tall rows the line has before `row`, and their height together.
bk_tall_sum bk_heights_line_before(const bk_heights *heights, uint32_t row);

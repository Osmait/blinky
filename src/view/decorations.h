// What marks a part of the text: errors, results of a search, the other brackets, breakpoints. Each
// one follows the text (`text/marks.h`) and says what is painted. How it looks belongs to the app,
// which finds it with a number.
#pragma once

// The app has some of these types too.
#define BLK_UNSTABLE
#include "blinky.h"

#include "base/arena.h"
#include "base/result.h"
#include "text/marks.h"

#include <stdbool.h>
#include <stdint.h>

typedef struct bk_document bk_document;

// What is painted. In Monaco each of these is the name of a class.
#define BK_PAINT_TEXT (1U << 0U)       // The letters: `inlineClassName`.
#define BK_PAINT_BACK (1U << 1U)       // A box behind or over them: `className`.
#define BK_PAINT_BLOCK (1U << 2U)      // One box for all its rows: `blockClassName`.
#define BK_PAINT_BEFORE (1U << 3U)     // Something before it: `beforeContentClassName`.
#define BK_PAINT_AFTER (1U << 4U)      // `afterContentClassName`.
#define BK_PAINT_GLYPH (1U << 5U)      // `glyphMarginClassName`.
#define BK_PAINT_LINES (1U << 6U)      // Between the numbers and the text: `linesDecorations...`.
#define BK_PAINT_FIRST_LINE (1U << 7U) // The same, only in its first line.
#define BK_PAINT_MARGIN (1U << 8U)     // `marginClassName`.
#define BK_PAINT_NUMBER (1U << 9U)     // `lineNumberClassName`.
#define BK_PAINT_RULER (1U << 10U)     // `overviewRuler`.
#define BK_PAINT_MINIMAP (1U << 11U)
#define BK_PAINT_ALL ((1U << 12U) - 1U)

#define BK_DECORATION_WHOLE_LINE (1U << 0U)
#define BK_DECORATION_SHOW_EMPTY (1U << 1U) // `showIfCollapsed`.
// Its letters may be wider or narrower than the others, so nobody can compute where they are.
#define BK_DECORATION_MOVES_LETTERS (1U << 2U)
#define BK_DECORATION_HIDE_IN_COMMENT (1U << 3U)
#define BK_DECORATION_HIDE_IN_STRING (1U << 4U)
#define BK_DECORATION_IS_PROBLEM (1U << 5U) // An error or a warning, which a view may leave out.
#define BK_DECORATION_IS_FONT (1U << 6U)    // Another font, which a view may leave out too.
#define BK_DECORATION_KEEPS_LANE (1U << 7U) // Every line has the lane of its glyph.
// Its lines go to one side, whatever is written in them: `textDirection`.
#define BK_DECORATION_FROM_LEFT (1U << 8U)
#define BK_DECORATION_FROM_RIGHT (1U << 9U)
#define BK_DECORATION_FLAGS ((1U << 10U) - 1U)

typedef blk_decoration bk_decoration;

typedef struct bk_decoration_options {
    bk_mark_range range;
    uint32_t marks; // BK_MARK_..., what it does when something is written at its ends.
    bk_decoration decoration;
} bk_decoration_options;

/// What is kept of one. The app has more room in its own, for what comes later.
typedef struct bk_decoration_entry {
    uint32_t look;
    uint32_t owner;
    int32_t order;
    uint32_t bits; // `paint`, `flags` and `lane`, one after the other.
} bk_decoration_entry;

typedef struct bk_decorations {
    bk_marks marks;
    bk_decoration_entry *entries; // One for each mark, with its index.
    uint64_t version;             // It goes up when one is added, changed or removed.
    uint32_t whole_count;         // The ones with BK_DECORATION_WHOLE_LINE.
    uint32_t directed_count;      // The ones with a direction.
} bk_decorations;

/// Which ones somebody wants.
typedef struct bk_decorations_filter {
    uint32_t owner;   // Of this one and of everybody. Zero is all of them.
    uint32_t paint;   // The ones that have some of these.
    uint32_t without; // Flags of the ones that are left out: BK_DECORATION_...
} bk_decorations_filter;

typedef struct bk_decoration_found {
    bk_mark mark;
    bk_mark_range range;
    bk_decoration decoration;
} bk_decoration_found;

typedef struct bk_decorations_walk {
    bk_marks_walk marks;
    bk_decorations_filter filter;
} bk_decorations_walk;

bk_decorations bk_decorations_create(bk_arena *arena, uint32_t count_max);

/// The same as `bk_marks_attach`. Leaving the document drops all of them.
bk_result bk_decorations_attach(bk_decorations *decorations, bk_document *document);
void bk_decorations_detach(bk_decorations *decorations, bk_document *document);

/// `BK_LIMIT_REACHED` if there is no room.
bk_result bk_decorations_add(
    bk_decorations *decorations, const bk_decoration_options *options, bk_mark *added);
void bk_decorations_remove(bk_decorations *decorations, bk_mark decoration);
void bk_decorations_change(
    bk_decorations *decorations, bk_mark decoration, const bk_decoration_options *options);
/// Removes the ones of an owner.
void bk_decorations_clear(bk_decorations *decorations, uint32_t owner);

bk_decoration bk_decorations_get(const bk_decorations *decorations, bk_mark decoration);

/// Goes over the ones that touch a range, also with an end, by where they start. Meanwhile, nothing
/// may change.
bk_decorations_walk bk_decorations_search(
    const bk_decorations *decorations, bk_mark_range range, const bk_decorations_filter *filter);
/// Only the ones with BK_DECORATION_WHOLE_LINE. How many others there are does not matter.
bk_decorations_walk bk_decorations_search_lines(
    const bk_decorations *decorations, bk_mark_range range, const bk_decorations_filter *filter);
bool bk_decorations_next(
    const bk_decorations *decorations, bk_decorations_walk *walk, bk_decoration_found *found);

/// What the ones that touch a line say of its direction, as `_getTextDirection` of Monaco: more
/// than zero from right to left, less from left to right, and zero if they say nothing or as much
/// of each. It does not matter what they paint.
int32_t bk_decorations_direction(
    const bk_decorations *decorations, bk_mark_range line, const bk_decorations_filter *filter);

// What a view paints: the rows on the screen with their letters, colours and marks, the zones
// between them, the cursors and the selections. It is the render state of PLAN.md.
//
// There are two frames. The one that the app has stays as it is until it asks for the next one,
// whatever happens to the text. The next one takes from it every row that did not change, and only
// makes the others. A row has a stamp, which is another number if what is painted in it changed:
// the app keeps what it drew for each stamp.
#pragma once

#include "base/arena.h"
#include "base/result.h"
#include "edit/colours.h"
#include "edit/cursor.h"
#include "text/marks.h"
#include "view/decorations.h"
#include "view/line_rows.h"
#include "view/projection.h"
#include "view/row_marks.h"
#include "view/row_pieces.h"
#include "view/row_text.h"
#include "view/scroll.h"

#include <stdbool.h>
#include <stdint.h>

#define BK_FRAME_ROW_IS_LAST (1U << 0U) // Of its line.
#define BK_FRAME_ROW_IS_CUT (1U << 1U)  // It has more letters, which are not here.
#define BK_FRAME_ROW_IS_LATE (1U << 2U) // It has no colours yet.
// It has letters with a look that may be wider or narrower: BK_DECORATION_MOVES_LETTERS.
#define BK_FRAME_ROW_MOVES_LETTERS (1U << 3U)

typedef struct bk_frame_row {
    uint64_t stamp; // Not of its place: a row that only moves keeps it.
    uint64_t top;   // Pixels from the start of everything, as the scroll.
    uint32_t height;
    uint32_t row;
    uint32_t line;
    uint32_t row_in_line;
    uint64_t start_width;  // The blanks before it, if it is not the first one of its line.
    uint64_t width_before; // The visible width of its line before it, for the tabs.
    uint32_t text;         // Where its letters start in the text of the frame.
    uint32_t bytes;
    uint32_t pieces;
    uint32_t pieces_count;
    uint32_t decorations;
    uint32_t decorations_count;
    uint32_t flags; // BK_FRAME_ROW_...
} bk_frame_row;

typedef struct bk_frame_zone {
    uint32_t zone; // The index of its mark.
    uint32_t height;
    uint64_t top;
} bk_frame_zone;

/// The part of a selection that is in a row.
typedef struct bk_frame_selection {
    uint32_t selection; // Which one of the ones that were given.
    uint32_t row;       // Of `rows`.
    bk_row_range range;
    uint32_t row_flags; // BK_ROW_STARTS and BK_ROW_ENDS. Without the second one it goes on.
} bk_frame_selection;

typedef struct bk_frame_cursor {
    uint32_t selection;
    uint32_t row; // Of `rows`.
    uint32_t at;  // A byte of the row.
} bk_frame_cursor;

/// In a piece, `token` is the type of its colour, or `BK_INDEX_NONE`. The app has to find its name
/// before the text changes, because the lexer may give the number to another one.
typedef struct bk_frame {
    bk_scroll_window window;
    bk_frame_row *rows;
    uint8_t *text;
    bk_row_pieces pieces;
    bk_row_decoration *decorations; // Of each row together, the ones painted first at the start.
    bk_frame_zone *zones;
    bk_frame_selection *selections;
    bk_frame_cursor *cursors;
    uint32_t rows_count;
    uint32_t text_bytes;
    uint32_t decorations_count;
    uint32_t zones_count;
    uint32_t selections_count;
    uint32_t cursors_count;
    // Things that did not fit. Letters are never lost without BK_FRAME_ROW_IS_CUT.
    uint32_t left_out;
    bool is_late; // Some colours are not the right ones yet: the next frames go on.
} bk_frame;

typedef struct bk_frame_limits {
    bk_row_pieces_limits pieces;
    uint32_t rows_max;
    uint32_t text_max;
    uint32_t decorations_max; // Of all the rows together.
    uint32_t zones_max;
    uint32_t selections_max; // Parts of them in rows, and cursors.
    uint32_t tokens_max;     // Of one row.
} bk_frame_limits;

/// What does not change from a frame to the next one. If it does, every row is made again.
typedef struct bk_frame_options {
    bk_decorations_filter filter; // `paint` is not read.
    uint32_t row_bytes_max;       // `stopRenderingLineAfter`, in bytes.
    uint32_t colour_lines;        // That one frame may colour to have the right state of its rows.
    bk_blanks blanks;
    bool is_control_shown;
} bk_frame_options;

/// What it paints. The decorations and the colours may be NULL.
typedef struct bk_frame_source {
    bk_scroll *scroll;
    const bk_decorations *decorations;
    bk_colours *colours;
    const bk_selection *selections;
    uint32_t selections_count;
    bk_affinity affinity; // Of the cursors, where two rows meet.
} bk_frame_source;

/// What is known of a row that was painted. Its line follows the text.
typedef struct bk_frame_memory {
    uint32_t line;
    uint32_t row_in_line;
    uint32_t joined;
    uint32_t state;  // Of the colours before its line.
    bool is_dirty;   // Its text changed.
    bool is_painted; // It has the colours of its state.
    bool has_selection;
} bk_frame_memory;

typedef struct bk_frames {
    bk_document *document;
    bk_frame frames[2];
    bk_frame_memory *memory[2];
    bk_frame_limits limits;
    bk_frame_options options;
    bk_row_tokens tokens;
    bk_row_range *selected; // Of the row that is being made.
    uint32_t *seen;         // The selections that some row may have.
    uint32_t current;       // The frame that the app has.
    uint64_t stamps;        // The last one given.
    uint64_t version;       // Of the projection, when the current frame was made.
    uint64_t epoch;         // Of the colours.
    const bk_colours *colours;
    bool is_stale; // No row may be used again.
} bk_frames;

bk_frames bk_frames_create(bk_arena *arena, const bk_frame_limits *limits);

/// From now on it follows a document. Its address cannot change meanwhile.
bk_result bk_frames_attach(
    bk_frames *frames, bk_document *document, const bk_frame_options *options);
void bk_frames_detach(bk_frames *frames);

void bk_frames_options_set(bk_frames *frames, const bk_frame_options *options);

/// Makes the next frame, which is valid until this is called again. NULL if the width of some
/// letter is missing (`bk_projection_is_rough`): then the last one is still valid.
const bk_frame *bk_frames_next(bk_frames *frames, const bk_frame_source *source);

/// The same from nothing: no row is taken from the last frame. The stamps say which ones changed,
/// also here.
const bk_frame *bk_frames_again(bk_frames *frames, const bk_frame_source *source);
